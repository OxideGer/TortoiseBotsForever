#pragma once

#include "TbSelfCommands.h"
#include "host/TbCharStore.h"
#include <map>

namespace TortoiseBots::self
{
// Read at most eight presets only for an explicit profile command. The sentinel row
// distinguishes an empty account from a failed read. Never persist the running flag.
using Profiles = std::map<std::string, Settings>;

inline bool ReadProfiles(std::string const& filter, Profiles& profiles)
{
    auto rows = TbCharStore::Query("SELECT profile_name, CAST(feature_mask AS CHAR), play_role, play_mode "
        "FROM tortoise_bots_self_profiles WHERE " + filter + " UNION ALL SELECT '', '0', '', '' LIMIT 10");
    if (!rows)
        return false;
    profiles.clear();
    do
    {
        auto fields = rows->Fetch();
        std::string name = fields[0].GetString();
        if (name.empty())
            continue;
        if (!ValidName(name) || profiles.size() >= 8)
            return false;
        Settings& item = profiles[name];
        item.role = fields[2].GetString();
        item.mode = fields[3].GetString();
        if (!ReadMask(item.features, fields[1].GetString()))
            return false;
    } while (rows->NextRow());
    return true;
}

inline std::string ProfileCommand(Settings& state, unsigned cls, std::uint32_t bnet,
    std::string const& action, std::string const& name, std::string& names)
{
    if (action == "list" ? !name.empty() : !ValidName(name))
        return "profile-name";
    if (action != "list" && action != "save" && action != "load" && action != "delete")
        return "profile-action";
    static bool const ready = TbCharStore::HasColumns("tortoise_bots_self_profiles",
        {"bnet", "profile_name", "feature_mask", "play_role", "play_mode"});
    auto const filter = "bnet=" + std::to_string(bnet);
    Profiles profiles;
    if (!bnet || !ready || !ReadProfiles(filter, profiles))
        return "profiles-unavailable";
    if (action == "load" || action == "delete")
    {
        auto it = profiles.find(name);
        if (it == profiles.end())
            return "profile-missing";
        if (action == "load")
        {
            auto const& item = it->second;
            if (!CanPlay(cls, item.role) || !SetMode(state, item.mode))
                return "profile-incompatible";
            state.role = item.role;
            state.plan = false;
            state.features = item.features;
            return {};
        }
        TbCharStore::Execute("DELETE FROM tortoise_bots_self_profiles WHERE " + filter + " AND profile_name='" + name + "'");
        if (!ReadProfiles(filter, profiles) || profiles.count(name))
            return "profile-delete-failed";
    }
    else if (action == "save")
    {
        auto const savedMask = Mask(state.features) & Mask(Features{});
        if (profiles.size() >= 8 && !profiles.count(name))
            return "profile-limit";
        // ValidName admits only [a-z0-9_-]. Role and mode come from the closed command vocabulary.
        TbCharStore::Execute("REPLACE INTO tortoise_bots_self_profiles "
            "(bnet,profile_name,feature_mask,play_role,play_mode) VALUES (" + std::to_string(bnet) + ",'" +
            name + "'," + std::to_string(savedMask) + ",'" + state.role + "','" + state.mode + "')");
        if (!ReadProfiles(filter, profiles) || !profiles.count(name))
            return "profile-save-failed";
        auto const& stored = profiles.at(name);
        if (stored.role != state.role || stored.mode != state.mode || Mask(stored.features) != savedMask)
            return "profile-save-failed";
    }
    for (auto const& item : profiles)
        names += (names.empty() ? "" : " ") + item.first;
    if (names.empty())
        names = "none";
    return {};
}
}
