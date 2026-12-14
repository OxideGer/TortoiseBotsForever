#include "host/TbText.h"
#include "host/TbTextCatalog.h"
#include "host/TbTextPure.h"
#include "host/ext/TbExtPhrasesPure.h"

#include "TbBotMgr.h"

#include "Common.h"
#include "Config.h"
#include "CreatureData.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "WorldSession.h"

#include <iterator>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace TortoiseBots
{
namespace tbtext
{
namespace
{
bool s_localize = false;

// The language each Battle.net account asked for; no entry follows the client.
std::unordered_map<uint32_t, uint8_t>& Choices()
{
    static std::unordered_map<uint32_t, uint8_t> choices;
    return choices;
}

std::unordered_set<std::string>& LoggedUnknownKeys()
{
    static std::unordered_set<std::string> keys;
    return keys;
}
} // namespace

void LoadConfig()
{
    s_localize = sConfigMgr->GetBoolDefault("TortoiseBots.Texts.Localize", false);
}

bool Enabled()
{
    return s_localize;
}

uint8_t LocaleOf(Player const* receiver)
{
    if (!receiver || (!s_localize && Choices().empty()))
        return LOCALE_enUS;
    WorldSession const* session = receiver->GetSession();
    if (!session)
        return LOCALE_enUS;
    if (BotMgr::Instance().IsKnownBot(receiver->GetGUID()))
        return LOCALE_enUS;
    if (int const chosen = Choice(session->GetBattlenetAccountId()); chosen >= 0)
        return static_cast<uint8_t>(chosen);
    if (!s_localize)
        return LOCALE_enUS;
    return static_cast<uint8_t>(session->GetSessionDbLocaleIndex());
}

std::string For(Player const* receiver, std::string_view key, std::vector<std::string> const& args)
{
    TextRow const* row = Find(kTextRows, std::size(kTextRows), key);
    if (!row)
    {
        std::string keyStr(key);
        if (LoggedUnknownKeys().insert(keyStr).second)
            TC_LOG_WARN("tortoisebots", "tbtext: unknown key {}", keyStr);
        return keyStr;
    }
    return Fill(Pick(*row, LocaleOf(receiver)), args);
}

void Whisper(Player* bot, Player* receiver, std::string_view key, std::vector<std::string> const& args)
{
    if (!bot || !receiver || !receiver->IsInWorld())
        return;
    bot->Whisper(For(receiver, key, args), LANG_UNIVERSAL, receiver);
}

std::string CreatureName(uint32_t entry, uint8_t locale)
{
    CreatureTemplate const* tpl = sObjectMgr->GetCreatureTemplate(entry);
    if (!tpl)
        return std::string();
    std::string name = tpl->Name;
    if (locale < TOTAL_LOCALES && locale != LOCALE_none && locale != LOCALE_enUS)
    {
        if (CreatureLocale const* cl = sObjectMgr->GetCreatureLocale(entry))
            ObjectMgr::GetLocaleString(cl->Name, static_cast<LocaleConstant>(locale), name);
    }
    return name;
}

std::string Phrase(Player const* receiver, std::string_view english, std::vector<std::string> const& args)
{
    return Fill(ext::phrases::Template(LocaleOf(receiver), english), args);
}

std::string Line(Player const* receiver, std::string_view english)
{
    return ext::phrases::Line(LocaleOf(receiver), english);
}

void SetChoice(uint32_t bnet, int locale)
{
    if (!bnet)
        return;
    if (locale >= 0 && locale < TOTAL_LOCALES && locale != LOCALE_none)
        Choices()[bnet] = static_cast<uint8_t>(locale);
    else
        Choices().erase(bnet);
}

int Choice(uint32_t bnet)
{
    auto const itr = Choices().find(bnet);
    return itr == Choices().end() ? -1 : int(itr->second);
}

} // namespace tbtext
} // namespace TortoiseBots
