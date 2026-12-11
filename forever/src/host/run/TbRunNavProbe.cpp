// #1248: see TbRunNavProbe.h. Built with TORTOISEBOTS_SLICE1 only.
#include "host/run/TbRunNavProbe.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbCoreGlue.h"

#include "MMapManager.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace TortoiseBots
{
namespace run
{
namespace navprobe
{
namespace
{
// The node pool of the probe's own query: far over the core's instance pool (1024) and the travel generator's (8192), so a
// search that ends without a route ended because it ran dry, not because it ran out of nodes (DT_OUT_OF_NODES is read and
// refused anyway).
constexpr int kProbeMaxNodes = 16384;
// The output buffer of a route: far over the core's own MAX_PATH_LENGTH; a route longer still reports DT_BUFFER_TOO_SMALL.
constexpr int kProbeMaxPolys = 2048;
// The polygons kept under each end: stacked floors (a ledge over a lava floor) are each tried, never just the nearest one.
constexpr int kProbeCandidates = 4;
constexpr int kProbeQueryPolys = 128;
constexpr unsigned short kAllFlags = 0xffff;

struct Candidates
{
    dtPolyRef refs[kProbeCandidates];
    float points[kProbeCandidates][3];
    int count = 0;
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

// The polygons the point stands over or near inside the box, nearest first, at most kProbeCandidates. False: the query
// itself failed (the caller reports Failed); an empty list with true is "no polygon in the box".
bool Collect(dtNavMeshQuery const& query, dtQueryFilter const& filter, float const* point, float const* extents, Candidates& out)
{
    out.count = 0;
    dtPolyRef polys[kProbeQueryPolys];
    int polyCount = 0;
    if (dtStatusFailed(query.queryPolygons(point, extents, &filter, polys, &polyCount, kProbeQueryPolys)))
        return false;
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
            continue;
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
            break;
        out.refs[out.count] = hit.ref;
        out.points[out.count][0] = hit.point[0];
        out.points[out.count][1] = hit.point[1];
        out.points[out.count][2] = hit.point[2];
        ++out.count;
    }
    return true;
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
    if (!leadPolys.count)
    {
        leadBox[1] = 50.0f;
        if (!Collect(query, filter, lead, leadBox, leadPolys))
            return facts::NavProbe::Failed;
    }
    if (!leadPolys.count)
        return facts::NavProbe::LeadOffMesh;

    Candidates memberPolys;
    float const memberBox[3] = { 3.0f, 5.0f, 3.0f };
    if (!Collect(query, filter, member, memberBox, memberPolys))
        return facts::NavProbe::Failed;
    if (!memberPolys.count)
        return facts::NavProbe::MemberOffMesh;

    bool limit = false;
    bool failed = false;
    dtPolyRef path[kProbeMaxPolys];
    for (int i = 0; i < memberPolys.count; ++i)
    {
        for (int j = 0; j < leadPolys.count; ++j)
        {
            int pathCount = 0;
            dtStatus const st = query.findPath(memberPolys.refs[i], leadPolys.refs[j], memberPolys.points[i],
                leadPolys.points[j], &filter, path, &pathCount, kProbeMaxPolys);
            if (dtStatusFailed(st))
            {
                failed = true;
                continue;
            }
            if (dtStatusDetail(st, DT_OUT_OF_NODES | DT_BUFFER_TOO_SMALL))
            {
                // A limit hit: even a route found this way may be a stub of a longer one, and no route is no proof.
                if (!dtStatusDetail(st, DT_PARTIAL_RESULT) && pathCount > 0 && path[pathCount - 1] == leadPolys.refs[j])
                    return facts::NavProbe::RouteExists;
                limit = true;
                continue;
            }
            if (dtStatusDetail(st, DT_PARTIAL_RESULT))
                continue; // ran dry without reaching it and without a limit: this pair is exhausted
            if (pathCount > 0 && path[pathCount - 1] == leadPolys.refs[j])
                return facts::NavProbe::RouteExists;
            limit = true; // success with a path that does not end at the target: not understood, never a proof
        }
    }
    if (failed)
        return facts::NavProbe::Failed;
    if (limit)
        return facts::NavProbe::Limit;
    return facts::NavProbe::Exhausted;
}
} // namespace navprobe
} // namespace run
} // namespace TortoiseBots

#endif // TORTOISEBOTS_SLICE1
