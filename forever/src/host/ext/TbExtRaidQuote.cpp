// The price check of the raid page: `raidquote <composition>` answers the plan `.bot hire raid` would run now, and the panel sends
// the same terms back as `hire raid <composition> confirm=<terms>`. Planning, refusals and the job are host/hire/TbHireRaid.cpp.
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbAddonChannel.h"
#include "host/ext/TbExtRaidQuote.h"
#include "host/ext/TbExtRaidQuotePure.h"
#include "host/ext/TbExtText.h"
#include "host/hire/TbHire.h"
#include "host/hire/TbHireConfig.h"

#include "TbBotMgr.h"

#include "GameTime.h"
#include "Player.h"
#include "ScriptMgr.h"

namespace TortoiseBots::ext
{
namespace raidquote
{
namespace
{
constexpr uint64 kQuoteLifeMs = 10 * 60 * 1000;

pure::QuoteBook g_quotes(kQuoteLifeMs);

uint64 Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(GameTime::Now().time_since_epoch()).count(); }

std::string CheckAgain(Player const* player)
{
    return Text(player, "That price check is no longer valid. Check the cost again. Nothing was hired.",
        "Diese Kostenpr\xC3\xBC" "fung gilt nicht mehr. Bitte die Kosten erneut pr\xC3\xBC" "fen. Es wurde niemand angeheuert.");
}

void HandleRaidQuote(Player* player, std::string_view args)
{
    uint64 const key = player->GetGUID().GetCounter();
    g_quotes.Drop(key);
    std::string words;
    std::string terms;
    if (!pure::SplitRaidConfirm(args, words, terms) || !terms.empty())
    {
        addon::Err(player, "raidquote", "usage", "raidquote <preset|composition> [tier] [level=<1-60>]");
        return;
    }
    hire::RaidOutcome const plan = hire::QuoteRaid(player, words);
    if (!plan.code.empty())
    {
        addon::Err(player, "raidquote", plan.code, plan.message);
        return;
    }
    terms = pure::RaidTerms(plan.planned, plan.planTanks, plan.planHealers, plan.planDps, plan.tier, plan.level, plan.quote);
    g_quotes.Issue(key, words, terms, Now());
    addon::Send(player, "TBM:RAID_QUOTE|" + terms);
}

class tortoisebots_ext_raidquote_player : public PlayerScript
{
public:
    tortoisebots_ext_raidquote_player() : PlayerScript("tortoisebots_ext_raidquote_player") { }

    void OnLogout(Player* player) override { g_quotes.Drop(player->GetGUID().GetCounter()); }
};

class tortoisebots_ext_raidquote_world : public WorldScript
{
public:
    tortoisebots_ext_raidquote_world() : WorldScript("tortoisebots_ext_raidquote_world") { }

    void OnStartup() override
    {
        if (pure::RaidHireAvailable(hire::Enabled(), hire::HireAnywhere(), BotMgr::Instance().RaidsEnabled(), hire::MaxCompanions()))
            addon::AdvertiseCap("raid-hire");
    }

    void OnShutdown() override { hire::RefundUnarrived(); }
};
}

bool TakeConfirmation(Player* hirer, std::string_view args, std::string& words, std::string& terms, std::string& code,
    std::string& message)
{
    uint64 const key = hirer->GetGUID().GetCounter();
    if (pure::SplitRaidConfirm(args, words, terms) && (terms.empty() || g_quotes.Take(key, words, terms, Now())))
        return true;
    code = "quote-changed";
    message = CheckAgain(hirer);
    return false;
}
}

void RegisterRaidQuote()
{
    addon::RegisterVerb("raidquote", &raidquote::HandleRaidQuote);
    new raidquote::tortoisebots_ext_raidquote_player();
    new raidquote::tortoisebots_ext_raidquote_world();
}
}

#endif
