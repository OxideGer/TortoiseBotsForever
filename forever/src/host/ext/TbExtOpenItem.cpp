#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtOpenItem.h"
#include "host/ext/TbExtOpenItemPure.h"

#include "host/TbHostThievery.h"

#include "Item.h"
#include "ItemTemplate.h"
#include "Player.h"
#include "SpellPackets.h"
#include "WorldSession.h"

namespace TortoiseBots::ext
{
bool OpenBagItem(Player* bot, Item* item)
{
    if (!bot || !item || !bot->GetSession())
        return false;

    openitem::Facts facts;
    facts.owned = item->GetOwnerGUID() == bot->GetGUID();
    facts.hasLoot = item->GetTemplate()->HasFlag(ITEM_FLAG_HAS_LOOT);
    facts.locked = item->GetTemplate()->GetLockID() != 0 && item->IsLocked();
    facts.wrapped = item->IsWrapped();
    facts.alive = bot->IsAlive();
    facts.trading = bot->GetTradeData() != nullptr;
    facts.freeSlots = bot->GetFreeInventorySlotCount();
    if (!openitem::MayOpen(facts))
        return false;

    ObjectGuid const guid = item->GetGUID();
    if (!bot->GetLootByWorldObjectGUID(guid))
    {
        WorldPackets::Spells::OpenItem packet{ WorldPacket(CMSG_OPEN_ITEM) };
        packet.Slot = item->GetBagSlot();
        packet.PackSlot = item->GetSlot();
        bot->GetSession()->HandleOpenItemOpcode(packet);
    }
    return tbhost::thievery::EmptyOpenedItem(bot, guid);
}
}

#endif
