#pragma once

#include "TbSelfControlPure.h"

namespace TortoiseBots::self
{
inline bool ValidName(std::string_view name)
{
    return !name.empty() && name.size() <= 24 && name != "none" &&
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == std::string_view::npos;
}

inline bool SetMode(Settings& state, std::string_view mode)
{
    if (mode != "auto" && mode != "combat" && mode != "raid" && mode != "custom")
        return false;
    state.mode = mode;
    if (mode != "custom")
    {
        state.features = {};
        if (mode != "auto")
            state.features.resurrect = false;
        if (mode == "raid")
            state.features.targeting = state.features.taunt = state.features.aggro = state.features.aoeaggro = false;
    }
    return true;
}

inline bool ReadMask(Features& features, std::string_view value)
{
    std::uint32_t mask = 0;
    auto end = value.data() + value.size();
    auto result = std::from_chars(value.data(), end, mask);
    return result.ec == std::errc{} && result.ptr == end && SetMask(features, mask);
}

inline bool Toggle(Settings& state, std::string_view key, std::string_view value)
{
    if (value != "on" && value != "off")
        return false;
    for (Switch const& feature : ExtraSwitches)
        if (key == feature.name)
            return Change(state, 0, key, value);
    for (Switch const& feature : Switches)
        if (key == feature.name)
        {
            state.features.*feature.field = value == "on";
            state.mode = "custom";
            return true;
        }
    return false;
}

// Stage the entire command, including the final token, before changing a live session.
inline bool Edit(Settings& state, unsigned cls, std::string const& verb, std::istringstream& input)
{
    Settings staged = state;
    std::string arg, extra;
    input >> arg;
    if (verb == "plan" && (arg == "on" || arg == "off"))
        staged.plan = arg == "on";
    else if (verb == "mode" || verb == "preset")
    {
        if (verb == "preset")
        {
            if (arg == "solo") arg = "auto";
            else if (arg == "dungeon") arg = "combat";
            else if (arg != "raid") return false;
        }
        if (!SetMode(staged, arg))
            return false;
    }
    else if (verb == "only" || (verb == "on" && !arg.empty() && !CanPlay(cls, arg)))
    {
        SetMask(staged.features, 0);
        do
        {
            if (!Toggle(staged, arg, "on"))
                return false;
        } while (input >> arg);
        if (verb == "on")
            staged.active = true;
    }
    else if (verb == "set")
    {
        if (arg.empty())
            return false;
        if (arg.front() >= '0' && arg.front() <= '9')
        {
            if (!ReadMask(staged.features, arg))
                return false;
            staged.mode = "custom";
        }
        else
        {
            do
            {
                if (!(input >> extra) || !Toggle(staged, arg, extra))
                    return false;
            } while (input >> arg);
        }
    }
    else if (!Change(staged, cls, verb, arg))
        return false;
    if (input >> extra)
        return false;
    if (verb == "off")
    {
        staged.plan = false;
        SetMask(staged.features, Mask(staged.features) & Mask(Features{}));
    }
    state = staged;
    return true;
}

inline std::string StateLine(Settings const& state)
{
    return std::string("attached=") + (state.active ? "1" : "0") + " marked=0 keys=client mode=" + state.mode +
        " role=" + state.role + " plan=" + (state.plan ? "1" : "0") + " features=" + std::to_string(Mask(state.features));
}
}
