// A player text of the companion suite in the two languages this fork writes. The receiver's own language choice and the
// module's switch decide (host/TbText.h).
#pragma once

#include "host/TbText.h"

#include "Common.h"

#include <string>

namespace TortoiseBots::ext
{
inline std::string Text(Player const* receiver, char const* english, char const* german)
{
    return tbtext::LocaleOf(receiver) == LOCALE_deDE ? german : english;
}
}
