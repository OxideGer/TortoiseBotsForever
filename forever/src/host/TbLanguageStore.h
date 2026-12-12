#pragma once

#include "host/TbCharStore.h"
#include "host/TbText.h"
#include "host/TbTextPure.h"
#include "Log.h"

namespace TortoiseBots::tbtext
{
// World thread. Only startup and explicit player commands access the store.
inline bool storeReady = false;

inline void LoadPreferences()
{
    storeReady = TbCharStore::HasColumns("tortoise_bots_language", { "bnet", "locale" });
    if (!storeReady)
    {
        TC_LOG_WARN("tortoisebots", "Language settings are temporary. Apply the characters language migration.");
        return;
    }
    unsigned count = 0;
    if (auto rows = TbCharStore::Query("SELECT bnet, locale FROM tortoise_bots_language WHERE bnet > 0 AND locale < 12 AND locale <> 9"))
    {
        do
        {
            auto* fields = rows->Fetch();
            SetLocale(fields[0].GetUInt32(), fields[1].GetUInt8());
            ++count;
        } while (rows->NextRow());
    }
    TC_LOG_INFO("tortoisebots", "Loaded {} bot language preferences", count);
}

inline bool ChooseLanguage(uint32_t bnet, uint8_t locale)
{
    if (!bnet || (locale != ClientLocale && (locale >= 12 || locale == 9)))
        return false;
    SetLocale(bnet, locale);
    if (!storeReady)
        return false;
    // Serialize updates so a quick switch followed by auto cannot leave a stale choice.
    std::string const account = std::to_string(bnet);
    if (locale == ClientLocale)
        TbCharStore::Execute("DELETE FROM tortoise_bots_language WHERE bnet=" + account);
    else
        TbCharStore::Execute("REPLACE INTO tortoise_bots_language (bnet,locale) VALUES (" + account + "," + std::to_string(locale) + ")");
    auto result = TbCharStore::Query("SELECT COALESCE(MAX(locale),255) FROM tortoise_bots_language WHERE bnet=" + account);
    return result && result->Fetch()[0].GetInt64() == locale;
}
}
