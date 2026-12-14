// `remote <bot> mail|take|money|send`: delivered mail at a mailbox, never cash on delivery, and one stack sent to the caller. The
// core's own mail handlers move everything.
#include "host/ext/TbExtRemote.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbHostGuildOrders.h"
#include "host/TbHostMailPure.h"
#include "host/TbHostTown.h"

#include "GameObject.h"
#include "GameTime.h"
#include "Mail.h"
#include "MailPackets.h"
#include "WorldPacket.h"
#include "WorldSession.h"

namespace TortoiseBots::ext::remote
{
namespace
{
constexpr std::size_t kMaxMailRows = 150;

GameObject* RequireMailbox(Request const& r)
{
    if (!RequireActive(r))
        return nullptr;
    GameObject* mailbox = tbhost::town::FindNearestMailbox(r.bot);
    if (!mailbox)
        Fail(r, "no-mailbox", "No mailbox is next to the bot.", "Beim Bot steht kein Briefkasten.");
    return mailbox;
}

bool Collectable(Mail const* mail)
{
    return mail && mail->state != MAIL_STATE_DELETED && mail->deliver_time <= GameTime::GetGameTime() && !mail->COD;
}

Mail const* RequireMail(Request const& r, std::uint64_t id)
{
    Mail const* mail = r.bot->GetMail(id);
    if (Collectable(mail))
        return mail;
    Fail(r, "changed", "That mail can no longer be collected. Refresh the view.",
        "Diese Post ist nicht mehr abholbar. Aktualisiere die Ansicht.");
    return nullptr;
}
}

void HandleMail(Request const& r)
{
    if (!RequireMailbox(r))
        return;
    std::size_t rows = 0;
    for (Mail const* mail : r.bot->GetMails())
    {
        if (!Collectable(mail))
            continue;
        std::string const id = std::to_string(mail->messageID);
        if (mail->money && rows < kMaxMailRows)
        {
            Send(r, Row(r.name, "mail", 0, mail->money, "money " + id + " " + std::to_string(mail->money)));
            ++rows;
        }
        for (MailItemInfo const& info : mail->items)
        {
            Item const* item = r.bot->GetMItem(info.item_guid);
            if (!item || rows >= kMaxMailRows)
                continue;
            Send(r, Row(r.name, "mail", item->GetEntry(), item->GetCount(), "take " + id + " " + std::to_string(info.item_guid)));
            ++rows;
        }
    }
    Send(r, End(r.name, "mail", rows));
}

void HandleTakeItem(Request const& r)
{
    std::uint64_t id = 0, attachment = 0;
    if (r.words.size() != 3 || !ParseNumber(r.words[1], id) || !ParseNumber(r.words[2], attachment))
    {
        Fail(r, "usage", "Usage: remote <bot> take <mail> <item>", "Aufruf: remote <Bot> take <Brief> <Gegenstand>");
        return;
    }
    GuardScope guard(r);
    GameObject* mailbox = Admitted(r, guard) ? RequireMailbox(r) : nullptr;
    Mail const* mail = mailbox ? RequireMail(r, id) : nullptr;
    if (!mail)
        return;
    Item* item = nullptr;
    for (MailItemInfo const& info : mail->items)
        if (info.item_guid == attachment)
            item = r.bot->GetMItem(attachment);
    if (!item)
    {
        Fail(r, "changed", "That item is no longer in the mail. Refresh the view.",
            "Der Gegenstand ist nicht mehr in der Post. Aktualisiere die Ansicht.");
        return;
    }
    ItemPosCountVec dest;
    if (r.bot->CanStoreItem(NULL_BAG, NULL_SLOT, dest, item, false) != EQUIP_ERR_OK)
    {
        Fail(r, "bags-full", "The bags have no room for it.", "In den Taschen ist kein Platz.");
        return;
    }
    if (!tbhost::town::TakeMailItem(r.bot, mailbox->GetGUID(), id, attachment))
    {
        Fail(r, "refused", "The mailbox refused that item.", "Der Briefkasten gibt den Gegenstand nicht heraus.");
        return;
    }
    guard.Keep();
    Done(r);
}

void HandleTakeMoney(Request const& r)
{
    std::uint64_t id = 0, money = 0;
    if (r.words.size() != 3 || !ParseNumber(r.words[1], id) || !ParseNumber(r.words[2], money) || !money)
    {
        Fail(r, "usage", "Usage: remote <bot> money <mail> <copper>", "Aufruf: remote <Bot> money <Brief> <Kupfer>");
        return;
    }
    GuardScope guard(r);
    GameObject* mailbox = Admitted(r, guard) ? RequireMailbox(r) : nullptr;
    Mail const* mail = mailbox ? RequireMail(r, id) : nullptr;
    if (!mail)
        return;
    if (mail->money != money)
    {
        Fail(r, "changed", "That mail holds another amount. Refresh the view.",
            "In dieser Post liegt ein anderer Betrag. Aktualisiere die Ansicht.");
        return;
    }
    if (!tbhost::town::TakeMailMoney(r.bot, mailbox->GetGUID(), id, money))
    {
        Fail(r, "refused", "The bot could not take the money.", "Der Bot konnte das Geld nicht nehmen.");
        return;
    }
    guard.Keep();
    Done(r);
}

void HandleSendStack(Request const& r)
{
    SlotRef at;
    std::uint32_t count = 0;
    if (r.words.size() != 5 || !ParseSlotRef(r.words, 1, at) || !ParseNumber32(r.words[4], count) || !count)
    {
        Fail(r, "usage", "Usage: remote <bot> send <guid> <bag> <slot> <count>",
            "Aufruf: remote <Bot> send <guid> <Tasche> <Platz> <Anzahl>");
        return;
    }
    GuardScope guard(r);
    GameObject* mailbox = Admitted(r, guard) ? RequireMailbox(r) : nullptr;
    if (!mailbox)
        return;

    if (PurseRestricted(r.caller, r.bot))
    {
        Fail(r, "not-yours", "That companion keeps its own belongings.", "Dieser Begleiter gibt seine Sachen nicht her.");
        return;
    }
    if (!InBags(r.bot, at.bag, at.slot))
    {
        Fail(r, "invalid", "Only items in the bags can be sent.", "Verschicken geht nur aus den Taschen.");
        return;
    }
    Item* item = RequireItem(r, at);
    if (!item)
        return;
    if (item->GetCount() != count)
    {
        Fail(r, "changed", "That stack has changed. Refresh the view.", "Der Stapel ist nicht mehr derselbe. Aktualisiere die Ansicht.");
        return;
    }
    if (tbhost::guild_orders::IsItemReservedForOrder(r.bot, item->GetEntry()))
    {
        Fail(r, "reserved", "The bot needs that for a guild order.", "Der Bot braucht das in einem Gildenauftrag.");
        return;
    }
    if (!item->CanBeTraded(true) || item->IsConjuredConsumable() || item->IsNotEmptyBag() || *item->m_itemData->Expiration)
    {
        Fail(r, "bound", "That item cannot be mailed.", "Der Gegenstand kann nicht verschickt werden.");
        return;
    }
    if (!r.bot->HasEnoughMoney(std::uint64_t(mail::kPostage)))
    {
        Fail(r, "no-money", "The bot cannot pay the postage.", "Der Bot kann das Porto nicht bezahlen.");
        return;
    }

    ObjectGuid const sent = item->GetGUID();
    std::uint64_t const before = r.bot->GetMoney();
    WorldPackets::Mail::SendMail packet{ WorldPacket(CMSG_SEND_MAIL) };
    packet.Info.Mailbox = mailbox->GetGUID();
    packet.Info.StationeryID = MAIL_STATIONERY_DEFAULT;
    packet.Info.SendMoney = 0;
    packet.Info.Cod = 0;
    packet.Info.Target = r.caller->GetName();
    packet.Info.Subject = Pick(r.caller, "Items from ", "Post von ") + r.bot->GetName();
    WorldPackets::Mail::SendMail::StructSendMail::MailAttachment attachment;
    attachment.AttachPosition = 0;
    attachment.ItemGUID = sent;
    packet.Info.Attachments.push_back(attachment);
    r.bot->GetSession()->HandleSendMail(packet);

    // The caller is online, so the core has finished by now: the stack left the bags or the mail was refused.
    if (r.bot->GetItemByGuid(sent))
    {
        Fail(r, "refused", "The mail was refused (full mailbox, faction or level).",
            "Die Post wurde abgelehnt (Postfach voll, Fraktion oder Stufe).");
        return;
    }
    tbhost::town::LogErrand("remote-mail", r.bot, nullptr, before, r.bot->GetMoney(), "to=" + r.caller->GetName());
    guard.Keep();
    Done(r);
}
}

#endif
