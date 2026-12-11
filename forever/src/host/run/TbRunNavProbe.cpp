// #1248: see TbRunNavProbe.h. Built with TORTOISEBOTS_SLICE1 only.
#include "host/run/TbRunNavProbe.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbCoreGlue.h"

#include "MMapManager.h"

#include <algorithm>
#include <unordered_set>
#include <cmath>
#include <cstddef>
#include <vector>

namespace TortoiseBots
{
namespace run
{
namespace navprobe
{
namespace
{
// The node pool of the probe's own query (the candidate polygons are read through it).
constexpr int kProbeMaxNodes = 2048;
// The flood's cap: a connected piece of the mesh larger than this is not fully visited and reads as a limit, never as a
// ruled-out route.
constexpr std::size_t kFloodMaxPolys = 60000;
// The polygons kept under each end: stacked floors (a ledge over a lava floor) are each tried, never just the nearest one.
constexpr int kProbeCandidates = 4;
constexpr int kProbeQueryPolys = 128;
constexpr unsigned short kAllFlags = 0xffff;

struct Candidates
{
    dtPolyRef refs[kProbeCandidates];
    float points[kProbeCandidates][3];
    int count = 0;
    // Every polygon the box holds is among the candidates: no overflow of the query's buffer, none past the candidate cap
    // and none lost to a failed closest-point read. A search from an incomplete set can find a route but never rule one out.
    bool complete = true;
};

// The world position to Detour's (y, z, x) layout, the one the core and the travel generator use.
void ToDetour(float x, float y, float z, float* out)
{
    out[0] = y;
    out[1] = z;
    out[2] = x;
}

bool TileLoaded(dtNavMesh const* mesh, float const* point)
{
    int tx = 0;
    int ty = 0;
    mesh->calcTileLoc(point, &tx, &ty);
    return mesh->getTileAt(tx, ty, 0) != nullptr;
}

// The polygons the point stands over or near inside the box, nearest first, at most kProbeCandidates; `complete` says whether
// that is every polygon in the box. False: the query itself failed (the caller reports Failed); an empty list with true is
// "no polygon in the box".
bool Collect(dtNavMeshQuery const& query, dtQueryFilter const& filter, float const* point, float const* extents, Candidates& out)
{
    out.count = 0;
    out.complete = true;
    dtPolyRef polys[kProbeQueryPolys];
    int polyCount = 0;
    dtStatus const found = query.queryPolygons(point, extents, &filter, polys, &polyCount, kProbeQueryPolys);
    if (dtStatusFailed(found))
        return false;
    // Detour's overflow is a success that returns an unspecified subset of the polygons.
    if (dtStatusDetail(found, DT_BUFFER_TOO_SMALL) || polyCount >= kProbeQueryPolys)
        out.complete = false;
    struct Hit
    {
        float dist;
        dtPolyRef ref;
        float point[3];
    };
    std::vector<Hit> hits;
    for (int i = 0; i < polyCount; ++i)
    {
        Hit hit;
        hit.ref = polys[i];
        bool over = false;
        if (dtStatusFailed(query.closestPointOnPoly(polys[i], point, hit.point, &over)))
        {
            out.complete = false; // a polygon of the box that could not be read is a dropped polygon
            continue;
        }
        float const dx = hit.point[0] - point[0];
        float const dy = hit.point[1] - point[1];
        float const dz = hit.point[2] - point[2];
        hit.dist = dx * dx + dy * dy + dz * dz;
        hits.push_back(hit);
    }
    std::sort(hits.begin(), hits.end(), [](Hit const& a, Hit const& b) { return a.dist < b.dist; });
    for (Hit const& hit : hits)
    {
        if (out.count >= kProbeCandidates)
        {
            out.complete = false; // polygons past the cap are never searched from
            break;
        }
        out.refs[out.count] = hit.ref;
        out.points[out.count][0] = hit.point[0];
        out.points[out.count][1] = hit.point[1];
        out.points[out.count][2] = hit.point[2];
        ++out.count;
    }
    return true;
}

// Where the tile across a border edge is: the side number of a portal edge (poly->neis) as Detour's own neighbour lookup
// reads it (0 +x, 1 +x+y, 2 +y, 3 -x+y, 4 -x, 5 -x-y, 6 -y, 7 +x-y).
void SideOffset(int side, int& dx, int& dy)
{
    static int const kDx[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
    static int const kDy[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
    dx = kDx[side & 7];
    dy = kDy[side & 7];
}

// Every polygon connected to `start` by any link, flags ignored, visited once. A visited polygon with a tile-border edge
// whose neighbour tile is not loaded, or an off-mesh connection with an end that is not linked, is where the piece
// continues beyond the loaded mesh (FloodObs::unloadedEdge); a piece over the cap is capHit. `targets` that were visited are
// marked in `hit`.
facts::FloodObs Flood(dtNavMesh const& mesh, dtPolyRef start, dtPolyRef const* targets, int targetCount, bool* hit)
{
    facts::FloodObs obs;
    std::unordered_set<dtPolyRef> seen;
    std::vector<dtPolyRef> stack;
    seen.insert(start);
    stack.push_back(start);
    int hitCount = 0;
    while (!stack.empty())
    {
        dtPolyRef const ref = stack.back();
        stack.pop_back();
        for (int t = 0; t < targetCount; ++t)
        {
            if (ref == targets[t] && !hit[t])
            {
                hit[t] = true;
                ++hitCount;
            }
        }
        if (hitCount == targetCount)
        {
            obs.reached = true; // every target visited; the answer for each is already marked
            return obs;
        }
        dtMeshTile const* tile = nullptr;
        dtPoly const* poly = nullptr;
        if (dtStatusFailed(mesh.getTileAndPolyByRef(ref, &tile, &poly)) || !tile || !poly || !tile->header)
        {
            obs.failed = true;
            return obs;
        }
        int links = 0;
        for (unsigned int i = poly->firstLink; i != DT_NULL_LINK; i = tile->links[i].next)
        {
            dtPolyRef const next = tile->links[i].ref;
            if (!next)
                continue;
            ++links;
            if (seen.insert(next).second)
            {
                if (seen.size() > kFloodMaxPolys)
                {
                    obs.capHit = true;
                    return obs;
                }
                stack.push_back(next);
            }
        }
        if (poly->getType() == DT_POLYTYPE_OFFMESH_CONNECTION)
        {
            if (links < 2)
                obs.unloadedEdge = true; // one end of the connection has no polygon linked (its tile is not loaded)
            continue;
        }
        for (int j = 0; j < poly->vertCount; ++j)
        {
            if (!(poly->neis[j] & DT_EXT_LINK))
                continue;
            int dx = 0;
            int dy = 0;
            SideOffset(poly->neis[j] & 0xff, dx, dy);
            if (!mesh.getTileAt(tile->header->x + dx, tile->header->y + dy, 0))
                obs.unloadedEdge = true;
        }
    }
    // Every target the flood did not visit is not reachable from `start`; the caller classifies each one.
    obs.reached = hitCount == targetCount;
    return obs;
}
} // namespace

facts::NavProbe ProbeRoute(std::uint32_t mapId, std::uint32_t instanceId, float ax, float ay, float az, float bx, float by,
    float bz)
{
    // The documented pattern for a search off a map-update thread: the thread flag, then the shared tile lock for the whole
    // search; the query is this call's own (the instance's shared query is not thread-safe).
    MMAP::ScopedThreadNavMeshQuery threadQuery;
    MMAP::NavMeshReadLock lock;
    MMAP::MMapManager* mmap = MMAP::MMapManager::instance();
    dtNavMesh* mesh = mmap ? mmap->GetNavMesh(mapId, instanceId) : nullptr;
    if (!mesh)
        return facts::NavProbe::NotRun;
    dtNavMeshQuery query;
    if (dtStatusFailed(query.init(mesh, kProbeMaxNodes)))
        return facts::NavProbe::NotRun;

    float member[3];
    float lead[3];
    ToDetour(ax, ay, az, member);
    ToDetour(bx, by, bz, lead);
    if (!TileLoaded(mesh, member) || !TileLoaded(mesh, lead))
        return facts::NavProbe::TileMissing;

    dtQueryFilter filter;
    filter.setIncludeFlags(kAllFlags);
    filter.setExcludeFlags(0);

    // The lead bot's polygons: the core's own first box, then its tall box (a lead bot a little off the floor).
    Candidates leadPolys;
    float leadBox[3] = { 3.0f, 5.0f, 3.0f };
    if (!Collect(query, filter, lead, leadBox, leadPolys))
        return facts::NavProbe::Failed;
    if (!leadPolys.count && !leadPolys.complete)
        return facts::NavProbe::Failed; // polygons were there but could not be read: neither on nor off the mesh
    if (!leadPolys.count)
    {
        leadBox[1] = 50.0f;
        if (!Collect(query, filter, lead, leadBox, leadPolys))
            return facts::NavProbe::Failed;
    }
    if (!leadPolys.count)
        return leadPolys.complete ? facts::NavProbe::LeadOffMesh : facts::NavProbe::Failed;

    Candidates memberPolys;
    float const memberBox[3] = { 3.0f, 5.0f, 3.0f };
    if (!Collect(query, filter, member, memberBox, memberPolys))
        return facts::NavProbe::Failed;
    if (!memberPolys.count)
        return memberPolys.complete ? facts::NavProbe::MemberOffMesh : facts::NavProbe::Failed;

    // One flood per member polygon, over every link of the mesh; one result per (member polygon, lead polygon) pair. The
    // pure combiner decides what the set proves (a route found anywhere is a route; no route is a proof only when both
    // endpoint sets are complete and every flood visited its whole piece with every border edge covered by a loaded tile).
    std::vector<facts::NavPair> results;
    for (int i = 0; i < memberPolys.count; ++i)
    {
        bool hit[kProbeCandidates] = {};
        facts::FloodObs const obs = Flood(*mesh, memberPolys.refs[i], leadPolys.refs, leadPolys.count, hit);
        for (int j = 0; j < leadPolys.count; ++j)
        {
            facts::FloodObs per = obs;
            per.reached = hit[j];
            results.push_back(facts::ClassifyFlood(per));
        }
    }
    return facts::CombineNavPairs(memberPolys.complete, leadPolys.complete, std::size_t(memberPolys.count), std::size_t(leadPolys.count),
        results);
}
} // namespace navprobe
} // namespace run
} // namespace TortoiseBots

#endif // TORTOISEBOTS_SLICE1
