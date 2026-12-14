// The stored language choice of a player, one per Battle.net account. The choices are read once at startup and answered from
// memory (host/TbText.cpp); only `.bot language` writes a row.
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbCharStore.h"
#include "host/TbText.h"
#include "host/TbTextPure.h"
#include "host/ext/TbExtLanguagePure.h"
#include "host/ext/TbExtWirePure.h"
#include "host/player/TbPlayerCmd.h"

#include "Log.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "WorldSession.h"

namespace TortoiseBots::ext
{
namespace
{
constexpr char const* kTable = "tb_language_choice";

bool s_stored = false;   // the table is there and was read

void Load()
{
    if (!TbCharStore::HasColumns(kTable, { "bnet_account", "locale" }))
    {
        TC_LOG_WARN("tortoisebots", "TortoiseBots: `{}` is missing from the characters database; `.bot language` lasts until the "
            "restart (apply forever/sql/characters/2026_12_13_00_tb_language_choice.sql)", kTable);
        return;
    }
    s_stored = true;
    std::uint32_t count = 0;
    if (QueryResult result = TbCharStore::Query("SELECT `bnet_account`, `locale` FROM `tb_language_choice`"))
    {
        do
        {
            Field* fields = result->Fetch();
            std::uint32_t const bnet = fields[0].GetUInt32();
            int const locale = language::FromTag(fields[1].GetString());
            // A choice made while the table was missing is newer than the row.
            if (locale < 0 || tbtext::Choice(bnet) >= 0)
                continue;
            tbtext::SetChoice(bnet, locale);
            ++count;
        } while (result->NextRow());
    }
    TC_LOG_INFO("tortoisebots", "TortoiseBots: {} language choice(s) loaded", count);
}

void Store(std::uint32_t bnet, int locale)
{
    std::string const account = std::to_string(bnet);
    if (language::Language const* entry = language::Find(locale))
        TbCharStore::Execute("INSERT INTO `tb_language_choice` (`bnet_account`, `locale`) VALUES (" + account + ", '" +
            std::string(entry->tag) + "') ON DUPLICATE KEY UPDATE `locale` = VALUES(`locale`)");
    else
        TbCharStore::Execute("DELETE FROM `tb_language_choice` WHERE `bnet_account` = " + account);
}

class tortoisebots_ext_language : public WorldScript
{
public:
    tortoisebots_ext_language() : WorldScript("tortoisebots_ext_language") { }

    void OnWorldInitialized() override { Load(); }

    // The table may be added while the server runs: a config reload finds it.
    void OnConfigLoad(bool reload) override
    {
        if (reload && !s_stored)
            Load();
    }
};
}

bool HandleLanguage(Player* player, std::string_view tail)
{
    WorldSession const* const session = player ? player->GetSession() : nullptr;
    std::uint32_t const bnet = session ? session->GetBattlenetAccountId() : 0;
    if (!bnet)
    {
        player::Refuse(player, "language", "no-account", "no Battle.net session");
        return true;
    }
    std::string const client = tbtext::LocaleTag(static_cast<std::uint8_t>(session->GetSessionDbLocaleIndex()));
    std::vector<std::string_view> const words = pure::Words(tail);
    int const before = tbtext::Choice(bnet);
    if (words.empty() || (words.size() == 1 && language::SameWord(words[0], "status")))
    {
        language::Language const* const entry = language::Find(before);
        player::Say(player, "TortoiseBots: language: " + std::string(entry ? entry->word : "auto") + " client=" + client +
            " feature=" + (tbtext::Enabled() ? "on" : "off"));
        return true;
    }
    int const wanted = words.size() == 1 ? language::FromWord(words[0]) : language::kUnknown;
    if (wanted == language::kUnknown)
    {
        player::Refuse(player, "language", "usage", ".bot language " + std::string(language::kWordList) + "|status");
        return true;
    }
    if (wanted != before)
    {
        tbtext::SetChoice(bnet, wanted);
        if (s_stored)
            Store(bnet, wanted);
    }
    language::Language const* const entry = language::Find(wanted);
    if (!entry)
        player::Say(player, "TortoiseBots: language: auto " + client);
    else if (s_stored)
        player::Say(player, "TortoiseBots: language: " + std::string(entry->word) + " saved for your account");
    else
        player::Say(player, "TortoiseBots: language: " + std::string(entry->word) +
            " until the server restarts (it could not be saved)");
    return true;
}

void RegisterLanguage()
{
    new tortoisebots_ext_language();
}
}

#endif
