// The companion creator: the look options of a race and gender, a look the client can draw before the character exists, and the
// edit of a live hire. Contract: TortoiseBotsForeverPanel_Creator.lua and the creator part of TortoiseBotsForeverPanel_Manager.lua.
//
// The preview is a creature display made of the same rows the game uses for a humanoid NPC: CreatureDisplayInfo (the race
// model), CreatureDisplayInfoExtra (race, gender, class) and one CreatureDisplayInfoOption per choice. They go to the asking
// session only, as a hotfix answer; no store of the server changes. The look itself is kept here, so a hire or an edit applies
// exactly what was drawn and never reads a look back from the client.
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbAddonChannel.h"
#include "host/ext/TbExtCreator.h"
#include "host/ext/TbExtGuardPure.h"
#include "host/ext/TbExtLegacy.h"
#include "host/ext/TbExtText.h"
#include "host/hire/TbHire.h"
#include "host/hire/TbHireProvision.h"
#include "host/hire/TbHireProvisionPure.h"
#include "runtime/HireLifecycle.h"

#include "TbBotMgr.h"

#include "CharacterCache.h"
#include "DB2LoadInfo.h"
#include "DB2Meta.h"
#include "DB2Stores.h"
#include "GameTime.h"
#include "Group.h"
#include "HotfixPackets.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "Timer.h"
#include "Util.h"
#include "WorldSession.h"

#include <algorithm>
#include <vector>

namespace TortoiseBots::ext
{
namespace creator
{
namespace
{
constexpr uint64 kPreviewLifeMs = 30 * 60 * 1000;
constexpr std::size_t kPreviewsPerPlayer = 8;
constexpr uint64 kRepeatHoldMs = 3000;
constexpr uint32 kMaxSurname = 24;   // what the panel's field takes; the core keeps up to 48

// CreatureDisplayInfoOption.db2 is not loaded by the core; the hash is the client file's own header field.
constexpr uint32 kDisplayOptionTable = 0x88C61AE6;

pure::PreviewBook g_previews(kPreviewLifeMs, kPreviewsPerPlayer);
pure::MutationGuard g_guard(kRepeatHoldMs);
pure::RowIds g_displayIds(1900000000, 200000000, 1);
pure::RowIds g_optionIds(100000000, 1790000000, pure::kMaxPicks);
pure::RowIds g_pushIds(1600000000, 500000000, 1);

using Customizations = std::vector<UF::ChrCustomizationChoice>;

uint64 Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(GameTime::Now().time_since_epoch()).count(); }
uint64 KeyOf(Player const* player) { return player->GetGUID().GetCounter(); }

// A choice bound to an achievement, a quest or a collected appearance is answered from the character that asks. The hire is a
// new character and has none of them, so such a choice is never offered.
bool NeedsHistory(ChrCustomizationReqEntry const* req)
{
    return req->GetFlags().HasFlag(ChrCustomizationReqFlag::HasRequirements) &&
        (req->AchievementID || req->QuestID || req->ItemModifiedAppearanceID);
}

struct Option
{
    ChrCustomizationOptionEntry const* entry = nullptr;
    std::vector<ChrCustomizationChoiceEntry const*> choices;
};

std::vector<Option> OptionsFor(WorldSession const* session, uint8 race, uint8 classId, uint8 gender)
{
    std::vector<Option> options;
    std::vector<ChrCustomizationOptionEntry const*> const* entries = sDB2Manager.GetCustomiztionOptions(race, gender);
    if (!entries)
        return options;
    Customizations const none;
    auto allowed = [&](int32 reqId)
    {
        ChrCustomizationReqEntry const* req = sChrCustomizationReqStore.LookupEntry(reqId);
        return !req || (!NeedsHistory(req) &&
            session->MeetsChrCustomizationReq(req, Races(race), Classes(classId), false, MakeChrCustomizationChoiceRange(none)));
    };
    for (ChrCustomizationOptionEntry const* entry : *entries)
    {
        if (!entry || (entry->Flags & static_cast<int32>(ChrCustomizationOptionFlag::Disabled)) || !allowed(entry->ChrCustomizationReqID))
            continue;
        // A race that shares its model lists an option twice.
        if (std::ranges::any_of(options, [&](Option const& seen) { return seen.entry->ID == entry->ID; }))
            continue;
        Option option;
        option.entry = entry;
        if (std::vector<ChrCustomizationChoiceEntry const*> const* choices = sDB2Manager.GetCustomiztionChoices(entry->ID))
            for (ChrCustomizationChoiceEntry const* choice : *choices)
                if (choice && allowed(choice->ChrCustomizationReqID))
                    option.choices.push_back(choice);
        if (option.choices.empty())
            continue;
        std::ranges::stable_sort(option.choices, [](ChrCustomizationChoiceEntry const* a, ChrCustomizationChoiceEntry const* b)
        {
            return std::pair(a->UiOrderIndex, a->ID) < std::pair(b->UiOrderIndex, b->ID);
        });
        options.push_back(std::move(option));
    }
    std::ranges::stable_sort(options, [](Option const& a, Option const& b)
    {
        return std::pair(a.entry->UiOrderIndex, a.entry->ID) < std::pair(b.entry->UiOrderIndex, b.entry->ID);
    });
    return options;
}

std::vector<pure::OptionChoices> Offered(std::vector<Option> const& options)
{
    std::vector<pure::OptionChoices> out;
    for (Option const& option : options)
    {
        pure::OptionChoices& row = out.emplace_back();
        row.optionId = option.entry->ID;
        for (ChrCustomizationChoiceEntry const* choice : option.choices)
            row.choiceIds.push_back(choice->ID);
    }
    return out;
}

std::string_view NameIn(LocalizedString const& name, LocaleConstant locale)
{
    char const* text = name[locale];
    if (!text || !*text)
        text = name[LOCALE_enUS];
    return text ? text : "";
}

// The complete, checked look for the picks. `judge` is the session whose character will wear it: the companion's own for an
// edit, the player's for a new hire (no offered choice depends on that player's history).
bool MakeLook(WorldSession* judge, uint8 race, uint8 classId, uint8 gender, std::vector<pure::Choice> const& base,
    std::vector<pure::Choice> const& picks, std::vector<pure::Choice>& look)
{
    std::vector<pure::OptionChoices> const offered = Offered(OptionsFor(judge, race, classId, gender));
    if (offered.empty() || !pure::ComposeLook(offered, base, picks, [](std::size_t n) { return std::size_t(urand(0, uint32(n - 1))); }, look))
        return false;
    if (look.empty() || look.size() > pure::kMaxPicks)
        return false;
    Customizations set(look.size());
    for (std::size_t i = 0; i < look.size(); ++i)
    {
        set[i].ChrCustomizationOptionID = look[i].optionId;
        set[i].ChrCustomizationChoiceID = look[i].choiceId;
    }
    judge->NormalizeDependentChoices(Races(race), Classes(classId), set);
    if (!judge->ValidateAppearance(Races(race), Classes(classId), Gender(gender), MakeChrCustomizationChoiceRange(set)))
        return false;
    for (std::size_t i = 0; i < look.size(); ++i)
        look[i].choiceId = set[i].ChrCustomizationChoiceID;
    return true;
}

// One table row as the client reads it, for a row no store holds: DB2StorageBase::WriteRecord without the store.
void WriteRow(DB2Meta const& meta, void const* row, ByteBuffer& out)
{
    uint8 const* at = static_cast<uint8 const*>(row) + (meta.HasIndexFieldInData() ? 0 : 4);
    for (uint32 field = 0; field < meta.FieldCount; ++field)
    {
        std::size_t width = 4;
        switch (meta.Fields[field].Type)
        {
            case FT_BYTE: width = 1; break;
            case FT_SHORT: width = 2; break;
            default: break;
        }
        width *= meta.Fields[field].ArraySize;
        out.append(at, width);
        at += width;
    }
}

bool SendPreview(Player* player, pure::Preview const& preview)
{
    ChrModelEntry const* model = sDB2Manager.GetChrModel(preview.race, preview.gender);
    CreatureDisplayInfoEntry const* body = model ? sCreatureDisplayInfoStore.LookupEntry(model->DisplayID) : nullptr;
    if (!body)
        return false;

    time_t const seconds = GameTime::GetGameTime();
    WorldPackets::Hotfix::HotfixConnect push;
    DB2Manager::HotfixId pushId;
    pushId.PushID = int32(g_pushIds.Next(seconds));
    pushId.UniqueID = rand32();
    auto add = [&](uint32 table, uint32 id, auto&& write)
    {
        std::size_t const before = push.HotfixContent.size();
        write(push.HotfixContent);
        WorldPackets::Hotfix::HotfixConnect::HotfixData& row = push.Hotfixes.emplace_back();
        row.Record.ID = pushId;
        row.Record.TableHash = table;
        row.Record.RecordID = int32(id);
        row.Record.HotfixStatus = DB2Manager::HotfixRecord::Status::Valid;
        row.Size = uint32(push.HotfixContent.size() - before);
    };

    // Options and the extra row first: the display is complete when the client learns of it.
    uint32 const firstOption = g_optionIds.Next(seconds);
    for (std::size_t i = 0; i < preview.look.size(); ++i)
        add(kDisplayOptionTable, firstOption + uint32(i), [&](ByteBuffer& out)
        {
            out << int32(preview.look[i].optionId) << int32(preview.look[i].choiceId) << int32(preview.id);
        });

    CreatureDisplayInfoExtraEntry extra = {};
    extra.ID = preview.id;
    extra.DisplayRaceID = int8(preview.race);
    extra.DisplaySexID = int8(preview.gender);
    extra.DisplayClassID = int8(preview.classId);
    add(sCreatureDisplayInfoExtraStore.GetTableHash(), preview.id, [&](ByteBuffer& out)
    {
        WriteRow(*sCreatureDisplayInfoExtraStore.GetLoadInfo()->Meta, &extra, out);
    });

    CreatureDisplayInfoEntry display = *body;
    display.ID = preview.id;
    display.ExtendedDisplayInfoID = int32(preview.id);
    add(sCreatureDisplayInfoStore.GetTableHash(), preview.id, [&](ByteBuffer& out)
    {
        WriteRow(*sCreatureDisplayInfoStore.GetLoadInfo()->Meta, &display, out);
    });

    player->SendDirectMessage(push.Write());
    return true;
}

struct Body
{
    uint8 classId = 0;
    uint8 race = 0;
    uint8 gender = 0;
};

// `<class> <race> <male|female>` of the creator page, a combination the core can make.
bool ReadBody(std::vector<std::string> const& words, std::size_t at, Body& body)
{
    if (words.size() < at + 3 || (words[at + 2] != "male" && words[at + 2] != "female"))
        return false;
    body.classId = hire::ParseClassWord(words[at]);
    body.race = hire::ParseRaceWord(words[at + 1]);
    body.gender = words[at + 2] == "female" ? GENDER_FEMALE : GENDER_MALE;
    return body.classId && body.race && sObjectMgr->GetPlayerInfo(body.race, body.classId);
}

std::string NoLook(Player const* player)
{
    return Text(player, "That appearance is not available. Choose again.",
        "Dieses Aussehen ist nicht verf\xC3\xBCgbar. Bitte neu w\xC3\xA4hlen.");
}

// creator <token> <class> <race> <gender> <option> <choice>
void HandleCreator(Player* player, std::string_view args)
{
    std::vector<std::string> const words = pure::SplitWords(args);
    uint32 slot = 0;
    uint32 number = 0;
    if (words.size() != 6 || !pure::IsRequestToken(words[0]) || !pure::ParseU32(words[4], slot) || !pure::ParseU32(words[5], number))
    {
        addon::Err(player, "creator", "usage", "creator <request> <class> <race> <male|female> <option> <choice>");
        return;
    }
    Body body;
    std::vector<Option> options;
    if (ReadBody(words, 1, body))
        options = OptionsFor(player->GetSession(), body.race, body.classId, body.gender);
    if (options.empty())
    {
        addon::Send(player, "TBM:CREATOR|" + words[0] + "|unavailable");
        return;
    }
    Option const& option = options[slot % options.size()];
    std::size_t const index = number % option.choices.size();
    ChrCustomizationChoiceEntry const* choice = option.choices[index];
    LocaleConstant const locale = player->GetSession()->GetSessionDbcLocale();
    addon::Send(player, pure::CreatorRow(words[0], options.size(), option.entry->ID, option.choices.size(), index, choice->ID,
        NameIn(option.entry->Name, locale), NameIn(choice->Name, locale)));
}

// The caller's own live hire. RequireBot answers the refusals about the character, this one adds that it must be a hire.
Player* RequireHire(Player* player, std::string_view verb, std::string_view name)
{
    Player* bot = RequireBot(player, verb, name, player::Tier::Owner);
    if (!bot)
        return nullptr;
    if (HireLifecycle::Instance().IsHired(bot->GetGUID()) && !HireLifecycle::Instance().IsDismissalPending(bot->GetGUID()))
        return bot;
    addon::Err(player, verb, "not-hired", Text(player, "Only a hired companion can be edited.",
        "Nur ein angeheuerter Begleiter kann bearbeitet werden."));
    return nullptr;
}

Player* RequireHireByGuid(Player* player, std::string_view verb, std::string_view guidText)
{
    uint32 low = 0;
    std::string name;
    if (!pure::ParseU32(guidText, low) || !low ||
        !sCharacterCache->GetCharacterNameByGuid(ObjectGuid::Create<HighGuid::Player>(low), name))
    {
        addon::Err(player, verb, "not-found", Text(player, "That companion is not here.", "Dieser Begleiter ist nicht hier."));
        return nullptr;
    }
    return RequireHire(player, verb, name);
}

// creatorpreview <token> <class> <race> <gender> <companion guid|0> <look|->
void HandlePreview(Player* player, std::string_view args)
{
    std::vector<std::string> const words = pure::SplitWords(args);
    std::vector<pure::Choice> picks;
    if (words.size() != 6 || !pure::IsRequestToken(words[0]) || !pure::ParseLook(words[5], picks))
    {
        addon::Err(player, "creatorpreview", "usage", "creatorpreview <request> <class> <race> <male|female> <companion|0> <look>");
        return;
    }
    Body body;
    if (!ReadBody(words, 1, body))
    {
        addon::Err(player, "creatorpreview", "unavailable", NoLook(player));
        return;
    }

    pure::Preview preview;
    preview.owner = KeyOf(player);
    preview.classId = body.classId;
    preview.race = body.race;
    preview.gender = body.gender;
    WorldSession* judge = player->GetSession();
    std::vector<pure::Choice> base;
    if (words[4] != "0")
    {
        Player* bot = RequireHireByGuid(player, "creatorpreview", words[4]);
        if (!bot)
            return;
        if (bot->GetClass() != body.classId || bot->GetRace() != body.race || bot->GetNativeGender() != body.gender)
        {
            addon::Err(player, "creatorpreview", "changed", Text(player, "That companion changed. Select it again.",
                "Dieser Begleiter hat sich ge\xC3\xA4ndert. Bitte erneut ausw\xC3\xA4hlen."));
            return;
        }
        preview.subject = bot->GetGUID().GetCounter();
        judge = bot->GetSession();
        for (UF::ChrCustomizationChoice const& worn : bot->m_playerData->Customizations)
            base.push_back({ worn.ChrCustomizationOptionID, worn.ChrCustomizationChoiceID });
    }
    if (!MakeLook(judge, body.race, body.classId, body.gender, base, picks, preview.look))
    {
        addon::Err(player, "creatorpreview", "unavailable", NoLook(player));
        return;
    }
    preview.id = g_displayIds.Next(GameTime::GetGameTime());
    if (!SendPreview(player, preview))
    {
        addon::Err(player, "creatorpreview", "unavailable", NoLook(player));
        return;
    }
    uint32 const id = preview.id;
    g_previews.Add(std::move(preview), Now());
    addon::Send(player, "TBM:CREATOR_PREVIEW|" + words[0] + "|" + std::to_string(id));
}

// creatorinspect <token> <name>
void HandleInspect(Player* player, std::string_view args)
{
    std::vector<std::string> const words = pure::SplitWords(args);
    if (words.size() != 2 || !pure::IsRequestToken(words[0]))
    {
        addon::Err(player, "creatorinspect", "usage", "creatorinspect <request> <companion>");
        return;
    }
    if (Player* bot = RequireHire(player, "creatorinspect", words[1]))
        addon::Send(player, "TBM:CREATOR_INSPECT|" + words[0] + "|" + std::to_string(bot->GetGUID().GetCounter()) + "|" +
            bot->GetName() + "|" + std::to_string(uint32(bot->GetClass())) + "|" + std::to_string(uint32(bot->GetRace())) + "|" +
            std::to_string(uint32(bot->GetNativeGender())));
}

// The same checks a player's new character name goes through. `name` comes back in the core's spelling.
bool CheckName(Player const* player, std::string& name, ObjectGuid self, std::string& code, std::string& message)
{
    LocaleConstant const locale = player->GetSession()->GetSessionDbcLocale();
    ResponseCodes const verdict = normalizePlayerName(name) ? ObjectMgr::CheckPlayerName(name, locale, true) : CHAR_NAME_NO_NAME;
    if (verdict == CHAR_NAME_TOO_LONG || verdict == CHAR_NAME_TOO_SHORT)
        message = Text(player, "A name has 2 to 12 letters.", "Ein Name hat 2 bis 12 Buchstaben.");
    else if (verdict != CHAR_NAME_SUCCESS || sObjectMgr->IsReservedName(name))
        message = Text(player, "That name is not allowed.", "Dieser Name ist nicht erlaubt.");
    if (!message.empty())
    {
        code = "bad-name";
        return false;
    }
    ObjectGuid const holder = sCharacterCache->GetCharacterGuidByName(name);
    if ((!holder.IsEmpty() && holder != self) || BotMgr::Instance().CreationInFlight(name))
    {
        code = "name-taken";
        message = Text(player, "That name is already taken.", "Dieser Name ist bereits vergeben.");
        return false;
    }
    return true;
}

// The core checks nothing but the length of a surname, so the rules here are the first name's without its 12 letters: one
// alphabet, no letter three times in a row, not on the reserved and profanity lists.
bool CheckSurname(Player const* player, std::string& surname, std::string& code, std::string& message)
{
    code = "bad-surname";
    if (!CharacterCache::AreSurnamesEnabled())
    {
        message = Text(player, "Surnames are turned off on this server.", "Nachnamen sind auf diesem Server ausgeschaltet.");
        return false;
    }
    message = Text(player, "That surname is not allowed.", "Dieser Nachname ist nicht erlaubt.");
    std::wstring wide;
    if (!normalizePlayerName(surname) || !Utf8toWStr(surname, wide) || wide.size() < 2 || wide.size() > kMaxSurname)
        return false;
    if (!isExtendedLatinString(wide, false) && !isCyrillicString(wide, false) && !isKoreanString(wide, false) &&
        !isChineseString(wide, false))
        return false;
    std::wstring lower = wide;
    wstrToLower(lower);
    for (std::size_t i = 2; i < lower.size(); ++i)
        if (lower[i] == lower[i - 1] && lower[i] == lower[i - 2])
            return false;
    if (sDB2Manager.ValidateName(lower, player->GetSession()->GetSessionDbcLocale()) != CHAR_NAME_SUCCESS ||
        sObjectMgr->IsReservedName(surname))
        return false;
    code.clear();
    message.clear();
    return true;
}

// A live character changes its name: the core has no call for it (its own rename works on a character that is logged out), so the
// places that keep a copy of the name follow here. The object, the lookup by name, the character cache (which also tells every
// client to ask again) and the party slot. The caller saves the character.
void Rename(Player* bot, std::string const& name)
{
    ObjectAccessor::RemoveObject(bot);
    bot->SetName(name);
    ObjectAccessor::AddObject(bot);
    if (Group* group = bot->GetGroup())
    {
        // The slot is the group's own and not const; the group only offers no way to rename a member.
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
            if (slot.guid == bot->GetGUID())
                const_cast<Group::MemberSlot&>(slot).name = name;
    }
}

// creatoredit <companion guid> <name|-> <surname|-> <preview|0>
void HandleEdit(Player* player, std::string_view args)
{
    std::vector<std::string> const words = pure::SplitWords(args);
    uint32 previewId = 0;
    if (words.size() != 4 || !pure::ParseU32(words[3], previewId))
    {
        addon::Err(player, "creatoredit", "usage", "creatoredit <companion> <name|-> <surname|-> <preview|0>");
        return;
    }
    Player* bot = RequireHireByGuid(player, "creatoredit", words[0]);
    if (!bot)
        return;
    if (!bot->IsAlive() || bot->IsInCombat() || bot->IsBeingTeleported() || bot->InBattleground() || bot->GetTrader())
    {
        addon::Err(player, "creatoredit", "busy", Text(player, "That companion is busy. Try again out of combat.",
            "Dieser Begleiter ist besch\xC3\xA4" "ftigt. Versuche es au\xC3\x9F" "erhalb des Kampfes erneut."));
        return;
    }

    std::string code;
    std::string message;
    std::string name = words[1] == "-" ? bot->GetName() : words[1];
    if (words[1] != "-" && !CheckName(player, name, bot->GetGUID(), code, message))
    {
        addon::Err(player, "creatoredit", code, message);
        return;
    }
    std::string const oldSurname = sCharacterCache->GetCharacterSurnameByGuid(bot->GetGUID());
    std::string surname = words[2] == "-" ? oldSurname : words[2];
    if (words[2] != "-" && !CheckSurname(player, surname, code, message))
    {
        addon::Err(player, "creatoredit", code, message);
        return;
    }
    Customizations look;
    if (previewId)
    {
        pure::Preview const* preview = g_previews.Find(KeyOf(player), previewId, Now());
        if (!preview || preview->subject != bot->GetGUID().GetCounter())
        {
            addon::Err(player, "creatoredit", "preview-expired", Text(player, "That preview has expired. Open it again.",
                "Diese Vorschau ist abgelaufen. Bitte erneut \xC3\xB6" "ffnen."));
            return;
        }
        for (pure::Choice const& choice : preview->look)
        {
            UF::ChrCustomizationChoice& row = look.emplace_back();
            row.ChrCustomizationOptionID = choice.optionId;
            row.ChrCustomizationChoiceID = choice.choiceId;
        }
        if (preview->classId != bot->GetClass() || preview->race != bot->GetRace() || preview->gender != bot->GetNativeGender() ||
            !bot->GetSession()->ValidateAppearance(Races(bot->GetRace()), Classes(bot->GetClass()), bot->GetNativeGender(),
                MakeChrCustomizationChoiceRange(look)))
        {
            addon::Err(player, "creatoredit", "unavailable", NoLook(player));
            return;
        }
    }

    bool const renamed = name != bot->GetName();
    bool const surnamed = surname != oldSurname;
    std::string const request = "edit " + std::string(args);
    if (!g_guard.Admit(KeyOf(player), request, Now()))
    {
        addon::Err(player, "creatoredit", "duplicate", Text(player, "That change is already being saved.",
            "Diese \xC3\x84nderung wird bereits gespeichert."));
        return;
    }
    if (renamed || surnamed || !look.empty())
    {
        std::string const oldName = bot->GetName();
        if (!look.empty())
            bot->SetCustomizations(Trinity::Containers::MakeIteratorPair(look.begin(), look.end()));
        if (surnamed)
            BotMgr::Instance().ApplyCharacterSurnames({ { bot->GetGUID().GetCounter(), surname } });
        if (renamed)
            Rename(bot, name);
        if (renamed || surnamed)
        {
            sCharacterCache->UpdateCharacterData(bot->GetGUID(), name);
            if (Group* group = bot->GetGroup())
                group->SendUpdate();
            // The surname is part of the create block only, so the players around get the companion once more.
            bot->DestroyForNearbyPlayers();
            bot->UpdateObjectVisibility();
        }
        bot->SaveToDB();
        TC_LOG_INFO("tortoisebots", "creator: {} edited {} ({}): name {} -> {}, surname {}, look {}", player->GetName(), oldName,
            bot->GetGUID().ToString(), oldName, name, surnamed ? "changed" : "kept", look.empty() ? "kept" : "changed");
    }
    addon::Ack(player, "creatoredit", "bot:" + bot->GetName(), 1, "saved");
}

class tortoisebots_ext_creator : public PlayerScript
{
public:
    tortoisebots_ext_creator() : PlayerScript("tortoisebots_ext_creator") { }

    void OnLogout(Player* player) override { g_previews.Forget(KeyOf(player)); }
};
}

bool ReadHire(Player* hirer, std::string_view tail, pure::HireOrder& order, std::string& rest, std::string& code, std::string& message)
{
    switch (pure::ReadHireOrder(tail, order, rest))
    {
        case pure::HireWordError::None:
            return true;
        case pure::HireWordError::Repeated:
            message = Text(hirer, "Give each choice only once.", "Jede Angabe nur einmal machen.");
            break;
        case pure::HireWordError::Name:
            message = Text(hirer, "Enter a name after name= or surname=.", "Nach name= oder surname= einen Namen angeben.");
            break;
        case pure::HireWordError::Professions:
            message = Text(hirer, "Choose one or two different primary professions, for example professions=mining.engineering.",
                "Einen oder zwei verschiedene Hauptberufe w\xC3\xA4hlen, zum Beispiel professions=mining.engineering.");
            break;
        case pure::HireWordError::Look:
        case pure::HireWordError::Preview:
            message = NoLook(hirer);
            break;
    }
    code = "bad-choice";
    return false;
}

bool ResolveHire(Player* hirer, pure::HireOrder const& order, hire::Selection& selection, std::string& code, std::string& message)
{
    if (order.key.empty())
        return true;
    selection.name = order.name;
    selection.surname = order.surname;
    selection.professions = order.professions;
    if (!selection.name.empty() && !CheckName(hirer, selection.name, ObjectGuid::Empty, code, message))
        return false;
    if (!selection.surname.empty() && !CheckSurname(hirer, selection.surname, code, message))
        return false;
    if (order.preview)
    {
        pure::Preview const* preview = g_previews.Find(KeyOf(hirer), order.preview, Now());
        if (!preview || preview->subject || preview->classId != selection.classId || preview->race != selection.race ||
            preview->gender != selection.gender)
        {
            code = "preview-expired";
            message = Text(hirer, "That preview has expired. Open it again.", "Diese Vorschau ist abgelaufen. Bitte erneut \xC3\xB6" "ffnen.");
            return false;
        }
        selection.look = preview->look;
    }
    else if (!order.picks.empty() && !MakeLook(hirer->GetSession(), selection.race, selection.classId, selection.gender, {},
        order.picks, selection.look))
    {
        code = "bad-choice";
        message = NoLook(hirer);
        return false;
    }
    if (!g_guard.Admit(KeyOf(hirer), "hire" + order.key, Now()))
    {
        code = "duplicate";
        message = Text(hirer, "That companion is already being hired.", "Dieser Begleiter wird bereits angeheuert.");
        return false;
    }
    return true;
}

void HireAnswered(Player* hirer, pure::HireOrder const& order, bool hired)
{
    if (!order.key.empty() && !hired)
        g_guard.Release(KeyOf(hirer), "hire" + order.key);
}

// ---- the creator requests of the older panels (host/ext/TbExtLegacy.h) ----
namespace
{
constexpr uint8 kOfferedClasses[] = { CLASS_WARRIOR, CLASS_PALADIN, CLASS_HUNTER, CLASS_ROGUE, CLASS_PRIEST, CLASS_SHAMAN, CLASS_MAGE, CLASS_WARLOCK, CLASS_DRUID };
constexpr uint32 kPrimarySkills[] = { 171, 164, 333, 202, 182, 165, 186, 393, 197 };
constexpr uint8 kRoleTank = 1, kRoleHealer = 2, kRoleDamage = 4;

uint8 RolesOf(uint8 classId)
{
    switch (classId)
    {
        case CLASS_WARRIOR: return kRoleTank | kRoleDamage;
        case CLASS_PALADIN:
        case CLASS_DRUID: return kRoleTank | kRoleHealer | kRoleDamage;
        case CLASS_SHAMAN: return uint8((hire::ShamanTankEnabled() ? kRoleTank : 0) | kRoleHealer | kRoleDamage);
        case CLASS_PRIEST: return kRoleHealer | kRoleDamage;
        default: return kRoleDamage;
    }
}

bool CreatorOn() { return hire::Enabled() && hire::HireAnywhere(); }

// Numbers divided by one mark. False: something else in between.
bool ReadNumbers(std::string_view text, char mark, std::vector<uint32>& out)
{
    while (!text.empty())
    {
        std::size_t const end = std::min(text.find(mark), text.size());
        uint32 value = 0;
        if (!pure::ParseU32(text.substr(0, end), value) || out.size() >= pure::kMaxPicks)
            return false;
        out.push_back(value);
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return true;
}

// Race, gender and class from three fields of a request; a combination the core can make.
bool LegacyBody(std::string const& race, std::string const& gender, std::string const& classId, Body& body)
{
    uint32 r = 0, g = 0, c = 0;
    if (!pure::ParseU32(race, r) || !pure::ParseU32(gender, g) || !pure::ParseU32(classId, c) || !r || r > 255 || g > 1 ||
        std::ranges::find(kOfferedClasses, uint8(std::min<uint32>(c, 255))) == std::end(kOfferedClasses) || !sObjectMgr->GetPlayerInfo(r, c))
        return false;
    body = { uint8(c), uint8(r), uint8(g) };
    return true;
}

// The n-th choice of each option; 0 stands for `zero`: no pick (the server rolls one) or the first one (the preview).
bool LegacyPicks(std::vector<Option> const& options, std::string_view look, bool firstForZero, std::vector<pure::Choice>& picks)
{
    std::vector<uint32> numbers;
    if (!ReadNumbers(look, ',', numbers) || numbers.size() > options.size())
        return false;
    numbers.resize(options.size());
    for (std::size_t i = 0; i < options.size(); ++i)
    {
        if (numbers[i] > options[i].choices.size())
            return false;
        uint32 const pick = numbers[i] ? numbers[i] : firstForZero ? 1 : 0;
        if (pick)
            picks.push_back({ options[i].entry->ID, options[i].choices[pick - 1]->ID });
    }
    return true;
}

void LegacyCaps(Player* player, uint32 seq, legacy::Fields const&)
{
    bool const on = CreatorOn();
    bool const surnames = CharacterCache::AreSurnamesEnabled();
    legacy::Answer(player, seq, "CREATOR_CAPS_RESP", { on ? "1" : "0", on ? "tortoisebots" : "none", "1f",
        surnames ? "1,1,0,1,1" : "1,0,0,1,1", std::to_string(hire::HiredOrMustering(player)), std::to_string(hire::HireLimit(player)),
        std::to_string(hire::QuoteFee(player, uint8(player->GetLevel()), 0)) + ",0,0,0,0", "0", surnames ? "1" : "0" });
}

void LegacyOptions(Player* player, uint32 seq, legacy::Fields const& fields)
{
    if (!CreatorOn())
        return legacy::Answer(player, seq, "CREATOR_OPTIONS_RESP", { "FEATURE_DISABLED" });
    std::string races, roles, looks, fallback = "0", skills;
    for (uint32 race = 1; race < 256; ++race)
    {
        std::string classes;
        for (uint8 classId : kOfferedClasses)
            if (sChrRacesStore.LookupEntry(race) && sObjectMgr->GetPlayerInfo(race, classId))
                classes += (classes.empty() ? "" : ".") + std::to_string(uint32(classId));
        if (!classes.empty())
            races += (races.empty() ? "" : ";") + std::to_string(race) + ":" + classes +
                (Player::TeamForRace(uint8(race)) == player->GetTeam() ? "" : "!");
    }
    for (uint8 classId : kOfferedClasses)
    {
        uint8 const can = RolesOf(classId);
        roles += (roles.empty() ? "" : ";") + std::to_string(uint32(classId)) + ":" + (can & kRoleTank ? "t" : "") +
            (can & kRoleHealer ? "h" : "") + (can & kRoleDamage ? "d" : "");
    }
    for (uint32 skill : kPrimarySkills)
        skills += (skills.empty() ? "" : ".") + std::to_string(skill);
    Body body;
    if (fields.size() >= 3 && LegacyBody(fields[0], fields[1], fields[2], body))
    {
        LocaleConstant const locale = player->GetSession()->GetSessionDbcLocale();
        for (Option const& option : OptionsFor(player->GetSession(), body.race, body.classId, body.gender))
        {
            std::string name(NameIn(option.entry->Name, locale));
            std::ranges::replace_if(name, [](char c) { return c == ':' || c == ';'; }, ' ');
            looks += (looks.empty() ? "" : ";") + name + ":" + std::to_string(option.choices.size());
        }
        if (ChrModelEntry const* model = sDB2Manager.GetChrModel(body.race, body.gender))
            fallback = std::to_string(model->DisplayID);
    }
    legacy::Answer(player, seq, "CREATOR_OPTIONS_RESP", { races, roles, looks, fallback, skills, "185.356.129" });
}

void LegacyPreview(Player* player, uint32 seq, legacy::Fields const& fields)
{
    Body body;
    std::vector<pure::Choice> picks;
    pure::Preview preview;
    if (fields.size() < 3 || !LegacyBody(fields[0], fields[1], fields[2], body))
        return legacy::Answer(player, seq, "CREATOR_PREVIEW_RESP", { "0", "0" });
    ChrModelEntry const* model = sDB2Manager.GetChrModel(body.race, body.gender);
    std::string const closest = model ? std::to_string(model->DisplayID) : "0";
    preview.owner = KeyOf(player);
    preview.classId = body.classId;
    preview.race = body.race;
    preview.gender = body.gender;
    std::vector<Option> const options = OptionsFor(player->GetSession(), body.race, body.classId, body.gender);
    if (!LegacyPicks(options, fields.size() > 3 ? fields[3] : std::string(), true, picks) ||
        !MakeLook(player->GetSession(), body.race, body.classId, body.gender, {}, picks, preview.look))
        return legacy::Answer(player, seq, "CREATOR_PREVIEW_RESP", { closest, "0" });
    preview.id = g_displayIds.Next(GameTime::GetGameTime());
    bool const sent = SendPreview(player, preview);
    legacy::Answer(player, seq, "CREATOR_PREVIEW_RESP", { closest, sent ? std::to_string(preview.id) : "0" });
}

std::string NameCode(std::string const& code) { return code == "name-taken" ? "NAME_UNAVAILABLE" : "INVALID_NAME"; }

void LegacyNameCheck(Player* player, uint32 seq, legacy::Fields const& fields)
{
    std::string name = fields.empty() ? std::string() : fields[0], code, message;
    bool const free = CheckName(player, name, ObjectGuid::Empty, code, message);
    legacy::Answer(player, seq, "CREATOR_NAMECHECK_RESP", { free ? "OK" : NameCode(code), message });
}

char const* LegacyCode(hire::Status status)
{
    switch (status)
    {
        case hire::Status::Ok: return "OK";
        case hire::Status::Disabled: return "FEATURE_DISABLED";
        case hire::Status::NoPermission: return "PERMISSION_DENIED";
        case hire::Status::RecruiterRequired: return "HIRE_RESTRICTED";
        case hire::Status::InvalidChoice: return "BAD_ARGUMENTS";
        case hire::Status::GroupFull: return "GROUP_FULL";
        case hire::Status::CapReached: return "OWNER_LIMIT_REACHED";
        case hire::Status::Poor: return "INSUFFICIENT_FUNDS";
        default: return "CREATION_FAILED";
    }
}

// request id | name | surname | race | class | role 0 tank 1 healer 2 damage | gender | spec | look | professions
void LegacyCreate(Player* player, uint32 seq, legacy::Fields const& fields)
{
    std::string const id = fields.empty() ? std::string("0") : fields[0];
    auto const refuse = [&](std::string const& code, std::string const& message)
    {
        legacy::Answer(player, seq, "CREATOR_CREATE_RESP", { id, code, "rejected", "0", "0", message });
    };
    Body body;
    uint32 role = 0;
    if (fields.size() < 7 || !pure::ParseU32(fields[5], role) || role > 2)
        return refuse("BAD_ARGUMENTS", {});
    if (!CreatorOn())
        return refuse("FEATURE_DISABLED", {});
    if (!LegacyBody(fields[3], fields[6], fields[4], body))
        return refuse("INVALID_RACE_CLASS", {});
    if (Player::TeamForRace(body.race) != player->GetTeam())
        return refuse("INVALID_FACTION", {});

    hire::Selection selection;
    selection.classId = body.classId;
    selection.race = body.race;
    selection.gender = body.gender;
    selection.role = uint8(1u << role);
    selection.roleGiven = true;
    selection.keep = true;
    selection.raidSlot = legacy::NextHireNeedsRaid(player);
    if (!(RolesOf(body.classId) & selection.role))
        return refuse("INVALID_ROLE", {});
    std::string code, message;
    selection.name = fields[1];
    if (!CheckName(player, selection.name, ObjectGuid::Empty, code, message))
        return refuse(NameCode(code), message);
    selection.surname = fields[2];
    if (!selection.surname.empty() && !CheckSurname(player, selection.surname, code, message))
        return refuse("INVALID_SURNAME", message);
    if (fields.size() > 8 && !fields[8].empty())
    {
        std::vector<pure::Choice> picks;
        if (!LegacyPicks(OptionsFor(player->GetSession(), body.race, body.classId, body.gender), fields[8], false, picks) ||
            !MakeLook(player->GetSession(), body.race, body.classId, body.gender, {}, picks, selection.look))
            return refuse("INVALID_APPEARANCE", NoLook(player));
    }
    if (fields.size() > 9)
    {
        std::vector<uint32> skills;
        bool good = ReadNumbers(fields[9], '.', skills) && skills.size() <= pure::kMaxHireProfessions;
        for (uint32 skill : skills)
            good = good && std::ranges::find(kPrimarySkills, skill) != std::end(kPrimarySkills);
        if (!good || (skills.size() == 2 && skills[0] == skills[1]))
            return refuse("INVALID_PROFESSION", {});
        selection.professions = skills;
    }
    std::string const key = "hire" + selection.name;
    if (!g_guard.Admit(KeyOf(player), key, Now()))
        return refuse("DUPLICATE_REQUEST", {});
    hire::Outcome const outcome = hire::Hire(player, selection, nullptr);
    if (outcome.status != hire::Status::Ok)
    {
        g_guard.Release(KeyOf(player), key);
        return refuse(LegacyCode(outcome.status), outcome.message);
    }
    legacy::Answer(player, seq, "CREATOR_CREATE_RESP", { id, "OK", "pending", "0", std::to_string(outcome.cost), {} });
}
}

void AddLegacyPages()
{
    legacy::Register("CREATOR_CAPS_REQ", &LegacyCaps);
    legacy::Register("CREATOR_OPTIONS_REQ", &LegacyOptions);
    legacy::Register("CREATOR_PREVIEW_REQ", &LegacyPreview);
    legacy::Register("CREATOR_NAMECHECK_REQ", &LegacyNameCheck);
    legacy::Register("CREATOR_CREATE_REQ", &LegacyCreate);
}
}

void RegisterCreator()
{
    addon::RegisterVerb("creator", &creator::HandleCreator);
    addon::RegisterVerb("creatorpreview", &creator::HandlePreview);
    addon::RegisterVerb("creatorinspect", &creator::HandleInspect);
    addon::RegisterVerb("creatoredit", &creator::HandleEdit);
    new creator::tortoisebots_ext_creator();
}

void LoadCreatorConfig() { }
}

#endif
