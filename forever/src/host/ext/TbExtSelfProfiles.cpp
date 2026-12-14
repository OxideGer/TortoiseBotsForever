// The stored profiles of the assistance, per Battle.net account. Every statement but the probe at config load is asynchronous;
// an answer finds its player by guid again.
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtSelf.h"

#include "host/TbCharStore.h"

#include "AsyncCallbackProcessor.h"
#include "DatabaseEnv.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "QueryCallback.h"
#include "WorldSession.h"

#include <algorithm>
#include <unordered_set>

namespace TortoiseBots::ext::self
{
namespace
{
bool s_available = false;
AsyncCallbackProcessor<QueryCallback> s_queries;
AsyncCallbackProcessor<TransactionCallback> s_writes;
// One request per account at a time: two characters of one account share the limit of eight.
std::unordered_set<uint32> s_busy;

struct Job
{
    ObjectGuid player;
    uint32 account = 0;
    Outcome order;
    Profile save;
    std::string request;
    ProfileAnswer answer = nullptr;
    bool written = false;
};

std::string Where(uint32 account)
{
    return " WHERE `bnet_account` = " + std::to_string(account);
}

void Finish(Job const& job, std::string_view kind, std::string const& body)
{
    s_busy.erase(job.account);
    if (Player* player = ObjectAccessor::FindConnectedPlayer(job.player))
        job.answer(player, job.request, kind, body);
}

void Read(Job job);

void Write(Job job, std::string const& sql)
{
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    trans->Append(sql.c_str());
    s_writes.AddCallback(CharacterDatabase.AsyncCommitTransaction(trans)).AfterComplete([job = std::move(job)](bool success) mutable
    {
        if (!success)
        {
            Finish(job, "error", job.order.op == ProfileOp::Save ? "profile-save-failed" : "profile-delete-failed");
            return;
        }
        job.written = true;
        Read(std::move(job));
    });
}

void Decide(Job job, std::vector<Profile> const& rows)
{
    std::vector<std::string> names;
    Profile const* row = nullptr;
    for (Profile const& profile : rows)
    {
        names.push_back(profile.name);
        if (profile.name == job.order.name)
            row = &profile;
    }
    if (job.order.op == ProfileOp::List)
        return Finish(job, "profiles", ProfilesBody(names));
    if (job.written)
    {
        bool const saved = job.order.op == ProfileOp::Save;
        if (saved != (row != nullptr))
            return Finish(job, "error", saved ? "profile-save-failed" : "profile-delete-failed");
        return Finish(job, "profiles", ProfilesBody(names));
    }
    if (job.order.op != ProfileOp::Save && !row)
        return Finish(job, "error", "profile-missing");
    if (job.order.op == ProfileOp::Load)
    {
        Player* player = ObjectAccessor::FindConnectedPlayer(job.player);
        State* state = Find(job.player);
        if (!player || !state)
            return Finish(job, "error", "profile-missing");
        if (!LoadProfile(state->set, *row, player->GetClass()))
            return Finish(job, "error", "profile-incompatible");
        state->plan = PlanView{};
        return Finish(job, "state", StateBody(state->set));
    }
    // The name passed ValidProfileName: no character of it needs escaping.
    std::string const key = std::to_string(job.account) + ", '" + job.order.name + "'";
    if (job.order.op == ProfileOp::Delete)
    {
        std::string const sql = "DELETE FROM `tb_self_profiles`" + Where(job.account) + " AND `name` = '" + job.order.name + "'";
        return Write(std::move(job), sql);
    }
    if (!row && rows.size() >= kMaxProfiles)
        return Finish(job, "error", "profile-limit");
    std::string const sql = "INSERT INTO `tb_self_profiles` (`bnet_account`, `name`, `mode`, `role`, `features`) VALUES (" + key + ", "
        + std::to_string(job.save.mode) + ", " + std::to_string(job.save.role) + ", " + std::to_string(job.save.features)
        + ") ON DUPLICATE KEY UPDATE `mode` = VALUES(`mode`), `role` = VALUES(`role`), `features` = VALUES(`features`)";
    Write(std::move(job), sql);
}

void Read(Job job)
{
    std::string const sql = "SELECT `name`, `mode`, `role`, `features` FROM `tb_self_profiles`" + Where(job.account)
        + " ORDER BY `name` LIMIT " + std::to_string(kMaxProfiles);
    s_queries.AddCallback(CharacterDatabase.AsyncQuery(sql.c_str()).WithCallback([job = std::move(job)](QueryResult result) mutable
    {
        std::vector<Profile> rows;
        if (result)
        {
            do
            {
                Field* fields = result->Fetch();
                Profile profile{ fields[0].GetString(), fields[1].GetUInt8(), fields[2].GetUInt8(), fields[3].GetUInt32() };
                if (ValidProfileName(profile.name))
                    rows.push_back(std::move(profile));
            } while (result->NextRow());
        }
        Decide(std::move(job), rows);
    }));
}
}

void ProbeProfiles()
{
    if (!SelfEnabled())
        return;
    bool answered = false;
    bool const found = TbCharStore::HasColumns("tb_self_profiles", { "bnet_account", "name", "mode", "role", "features" }, &answered);
    if (answered)
        s_available = found;
}

void PollProfiles()
{
    s_queries.ProcessReadyCallbacks();
    s_writes.ProcessReadyCallbacks();
}

void RunProfile(Player* player, State& state, Outcome const& out, std::string request, ProfileAnswer answer)
{
    uint32 const account = player->GetSession()->GetBattlenetAccountId();
    if (!s_available || !account)
        return answer(player, request, "error", "profiles-unavailable");
    if (!s_busy.insert(account).second)
        return answer(player, request, "error", "profile-busy");
    Job job;
    job.player = player->GetGUID();
    job.account = account;
    job.order = out;
    job.save = ProfileOf(out.name, state.set);
    job.request = std::move(request);
    job.answer = answer;
    Read(std::move(job));
}
}

#endif
