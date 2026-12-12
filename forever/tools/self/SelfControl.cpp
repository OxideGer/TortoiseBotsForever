#include <catch2/catch_all.hpp>
#include "../../src/host/player/self/TbSelfControlPure.h"

using namespace TortoiseBots::self;

TEST_CASE("Self control keeps role choices while off and never partially applies a bad command")
{
    Settings settings;
    CHECK_FALSE(settings.active);
    CHECK(Change(settings, 2, "role", "tank"));
    CHECK_FALSE(settings.active);
    CHECK(Change(settings, 2, "on", ""));
    CHECK(settings.active);
    CHECK(settings.role == "tank");
    CHECK_FALSE(Change(settings, 2, "on", "hybrid"));
    CHECK(settings.role == "tank");
    CHECK_FALSE(Change(settings, 2, "off", "extra"));
    CHECK(settings.active);
    CHECK(Change(settings, 2, "off", ""));
    CHECK_FALSE(settings.active);
    CHECK(settings.role == "tank");
    CHECK(Change(settings, 2, "reset", ""));
    CHECK(settings.role == "auto");
}

TEST_CASE("Self control and lazy share Classic class restrictions")
{
    for (unsigned cls : {1u, 2u, 3u, 4u, 5u, 7u, 8u, 9u, 11u})
    {
        CHECK(CanPlay(cls, "auto"));
        CHECK(CanPlay(cls, "dps"));
        CHECK(CanPlay(cls, "tank") == (cls == 1 || cls == 2 || cls == 11));
        CHECK(CanPlay(cls, "healer") == (cls == 2 || cls == 5 || cls == 7 || cls == 11));
        CHECK(CanPlay(cls, "healer") == CanPlay(cls, "heal"));
        CHECK_FALSE(CanPlay(cls, "hybrid"));
    }
}

TEST_CASE("Automatic presses leave manual casts and unengaged enemies alone")
{
    CHECK_FALSE(MayAssist(false, false, true, true));
    CHECK_FALSE(MayAssist(true, true, true, true));
    CHECK_FALSE(MayAssist(true, false, true, false));
    CHECK(MayAssist(true, false, true, true));
    CHECK(MayAssist(true, false, false, false));
}

#include "../../src/host/player/self/TbSelfOptions.h"

TEST_CASE("Each self-control switch is independent and a bad value is rejected")
{
    for (Switch const& feature : Switches)
    {
        Settings settings;
        CHECK(Change(settings, 5, feature.name, "off"));
        CHECK_FALSE(Change(settings, 5, feature.name, "yes"));
        CHECK_FALSE(settings.active);
        for (Switch const& check : Switches)
            CHECK((settings.features.*check.field) == (feature.name != check.name));
        CHECK(Change(settings, 5, feature.name, "on"));
        CHECK(settings.features.*feature.field);
    }
}

TEST_CASE("Heal filters distinguish the player, the party, other raid groups and pets")
{
    Features features;
    features.healself = false;
    features.healraid = false;
    CHECK_FALSE(CanHealTarget(features, true, true, false));
    CHECK(CanHealTarget(features, true, true, true));
    CHECK(CanHealTarget(features, false, true, false));
    CHECK_FALSE(CanHealTarget(features, false, false, false));
    features.pet = false;
    CHECK_FALSE(CanHealTarget(features, false, true, true));
    features.healgroup = false;
    CHECK_FALSE(CanHealTarget(features, false, true, false));
}

TEST_CASE("Self-control exclusions apply before ranking without disabling the remaining rotation")
{
    using namespace LazyKey;
    using namespace LazyKey::Id;
    Input in;
    in.known = in.ready = {Counterspell, ArcaneExplosion, Frostbolt, Shoot, Taunt, MendPet, ChainHeal};
    in.cls = kMage;
    in.target_interruptible = true;
    in.has_target = in.target_in_range = in.in_combat = true;
    in.attackers_close = 4;
    in.mana_pct = 100;
    CHECK(Pick(in).spell == Counterspell);
    Features options;
    options.interrupt = options.autoattack = options.aoe = options.taunt = options.pet = options.healraid = false;
    ApplyFeatures(in, options);
    CHECK_FALSE(Can(in, Counterspell));
    CHECK_FALSE(Can(in, ArcaneExplosion));
    CHECK_FALSE(Can(in, Shoot));
    CHECK_FALSE(Can(in, Taunt));
    CHECK_FALSE(Can(in, MendPet));
    CHECK_FALSE(Can(in, ChainHeal));
    CHECK(Pick(in).spell == Frostbolt);
}

#include "../../src/host/player/self/TbSelfText.h"

TEST_CASE("Combat assistance and lazy replies cover all client languages and retain their parameters")
{
    namespace text = TortoiseBots::tbtext;
    using namespace TortoiseBots::self::messages;
    for (text::TextRow const* row : {&Disabled, &LazyUsage, &Unknown, &Usage, &Unavailable, &Status, &On,
                                     &Off, &NoRotation, &WarlockOnly, &TooClose, &OutOfRange, &Resources})
    {
        CAPTURE(row->key);
        auto const english = text::Pick(*row, 0);
        CHECK(text::Pick(*row, 9) == english);
        CHECK(text::Pick(*row, text::ClientLocale) == english);
        for (std::uint8_t locale = 0; locale < 12; ++locale)
        {
            if (locale == 9)
                continue;
            CAPTURE(text::LocaleTag(locale));
            REQUIRE(row->cell[locale] != nullptr);
            auto const translated = text::Pick(*row, locale);
            REQUIRE_FALSE(translated.empty());
            CHECK(translated == row->cell[locale]);
            auto const line = text::Fill(translated, {"<spell>", "<role>"});
            CHECK((line.find("<spell>") != std::string::npos) == (english.find("{1}") != std::string_view::npos));
            CHECK((line.find("<role>") != std::string::npos) == (english.find("{2}") != std::string_view::npos));
            CHECK(line.find('{') == std::string::npos);
        }
    }
    CHECK(text::Fill(text::Pick(Status, 3), {"an", "tank"}) == "Kampfhilfe an, Rolle tank.");
}
