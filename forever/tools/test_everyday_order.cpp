#include "forever/src/host/chat/TbEverydayOrderPure.h"
#include "forever/src/host/chat/TbChatInPure.h"

#include <cassert>
#include <cstdio>

using namespace TortoiseBots::chatin;

int main()
{
    struct Example { char const* line; char const* order; };
    Example const examples[] = {
        { "Wait here!", "stay" }, { "follow me", "follow" }, { "get off your mount", "dismount" },
        { "по коням", "mount" }, { "жди", "stay" }, { "ко мне", "come" },
        { "Folgt mir!", "follow" }, { " wartet hier. ", "stay" }, { "kommt her", "come" },
        { "aufsitzen", "mount" }, { "absitzen", "dismount" },
        { "suivez-moi", "follow" }, { "attendez ici", "stay" }, { "pied à terre", "dismount" },
        { "¡síganme!", "follow" }, { "esperen aquí", "stay" }, { "venid aquí", "come" },
        { "me sigam", "follow" }, { "espera aí", "stay" }, { "montem", "mount" },
        { "따라와", "follow" }, { "이리 와요！", "come" }, { "탈것 내려", "dismount" },
        { "跟我来。", "follow" }, { "别动", "stay" }, { "上坐骑", "mount" },
        { "跟我來！", "follow" }, { "過來", "come" }, { "下坐騎", "dismount" }
    };
    for (auto const& example : examples)
    {
        assert(EverydayOrder(example.line, true) == example.order);
        assert(EverydayOrder(example.line, false).empty());
    }
    for (auto line : { "", "！", "folgt mir bitte", "wartet  hier", "wartet hier?", "suivez-moi demain",
                       "跟我来拿东西", "follow me please", "@tank folgt mir", ";folgt mir", "follow", "stay" })
        assert(EverydayOrder(line, true).empty());

    ChatInFacts facts;
    facts.text = "folgt mir";
    facts.senderReal = facts.authorized = facts.engine = true;
    for (unsigned kind : { KindWhisper, KindParty, KindPartyLeader })
    {
        facts.kind = kind;
        assert(Judge(facts).accepted());
        facts.authorized = false;
        assert(Judge(facts).code == Code::NotAuthorized);
        facts.authorized = true;
        facts.lang = LangAddon;
        assert(Judge(facts).code == Code::Addon);
        facts.lang = 0;
    }
    facts.sameSubGroup = false;
    assert(Judge(facts).code == Code::OtherSubGroup);
    std::puts("PASS: localized everyday orders and chat admission");
}
