// Included from TbAddonInv.cpp inside TortoiseBots::inv. Queries return the
// operation arguments alongside each row. Always resolve those arguments
// again against live state before acting, including service proximity.
namespace
{
bool IsCampSpell(uint32 spell)
{
    // Match Classic/world/classic_go_scripts.cpp CampPlacements. This core
    // has no exported camp registry. Fires are identified by their focus.
    static std::set<uint32> const placements = {
        1307229,1307230,1307234,1307239,1307240,1307244,1307245,1307251,
        1307254,1307259,1307266,1307223,1307242,1307243,1307246,1307247,
        1307248,1307255,1307261,1307264,1307265,1307392,1307174,1307175,
        1307172,1307176,1307386,1307395,1307391,1307393,1307397,1307396
    };
    SpellInfo const* info = sSpellMgr->GetSpellInfo(spell, DIFFICULTY_NONE);
    if (!info)
        return false;
    if (placements.count(spell))
        return true;
    for (SpellEffectInfo const& effect : info->GetEffects())
        if (effect.Effect == SPELL_EFFECT_TRANS_DOOR && effect.MiscValue > 0)
            if (auto const* go = sObjectMgr->GetGameObjectTemplate(uint32(effect.MiscValue)))
                if (go->GetSpellFocusType() == 4)
                    return true;
    return false;
}

bool IsProvision(ItemTemplate const* proto)
{
    using Usage = ai::ItemUsageValue;
    return proto && (Usage::IsHpFoodOrDrink(proto) || Usage::IsManaFoodOrDrink(proto) ||
        Usage::IsBandage(proto) || Usage::IsHealingPotion(proto) || Usage::IsManaPotion(proto));
}

std::string ItemArgs(Item* item)
{
    return std::to_string(item->GetGUID().GetCounter()) + " " +
        std::to_string(item->GetBagSlot()) + " " + std::to_string(item->GetSlot());
}

// Other bots contribute only stock that can leave their bags. Buying for a
// plan does not move those items or change the ownership of a purchase.
uint32 CampStock(Player* holder, Player* caster, uint32 entry)
{
    if (tbhost::guild_orders::IsItemReservedForOrder(holder, entry))
        return 0;
    uint32 count = 0;
    holder->ForEachItem(ItemSearchLocation::Inventory, [&](Item* item)
    {
        if (item->GetEntry() == entry && CarriedSlot(holder, item->GetPos()) &&
            CurrentItem(holder, item, item->GetGUID().GetCounter()) &&
            (holder == caster || item->CanBeTraded(false, true)))
            count += item->GetCount();
        return ItemSearchCallbackResult::Continue;
    });
    return count;
}

struct CampOffer
{
    Creature* vendor = nullptr;
    uint32 slot = 0;
    uint32 quantity = 0;
    uint64 copper = 0;
};

CampOffer QuoteCampOrder(Player* buyer, uint32 entry, uint32 missing)
{
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry);
    if (!missing || !proto || !proto->GetBuyPrice() || proto->GetBuyCount() > 200 ||
        RemoteBusy(buyer) || tbhost::guild_orders::IsItemReservedForOrder(buyer, entry))
        return {};
    uint32 const bundle = proto->GetBuyCount();
    uint32 const bundles = std::min<uint32>((missing + bundle - 1) / bundle, 200 / bundle);
    uint64 const cost = uint64(bundles) * proto->GetBuyPrice();
    uint32 const count = bundles * bundle;
    ItemPosCountVec dest;
    if (!buyer->HasEnoughMoney(cost) || buyer->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, entry, count) != EQUIP_ERR_OK)
        return {};
    for (Creature* candidate : ai::ServiceCreaturesInReach(buyer))
    {
        Creature* vendor = tbhost::town::NpcIfCanInteract(buyer, candidate->GetGUID(), UNIT_NPC_FLAG_VENDOR);
        VendorItemData const* stock = vendor ? vendor->GetVendorItems() : nullptr;
        if (!stock)
            continue;
        for (uint32 i = 0; i < stock->GetItemCount(); ++i)
        {
            VendorItem const* offer = stock->GetItem(i);
            if (offer && offer->item == entry && !offer->ExtendedCost &&
                (!offer->maxcount || vendor->GetVendorItemCurrentCount(offer) >= count) &&
                tbhost::town::CheckVendorItemAllowed(buyer, vendor, *offer))
                return { vendor, i, count, cost };
        }
    }
    return {};
}

void HandleRemote(Player* requester, std::string_view args)
{
    std::istringstream input{std::string(args)};
    std::string name, op, extra;
    input >> name >> op;
    bool const read = op == "mail" || op == "equip" || op == "supply" || op == "camp" || op == "plan" || op == "route";
    Player* bot = RemoteTarget(requester, name, "remote", !read);
    if (!bot)
        return;
    name = addon::Safe(bot->GetName());
    auto fail = [&](std::string_view why) { addon::Err(requester, "remote", "invalid", why); };
    auto ack = [&]() { addon::Ack(requester, "remote", ItemScope(name), 1, op); };
    auto number = [&](auto& value) { std::string s; return (input >> s) && PositiveNumber(s, value); };
    auto slot = [&](uint32& value) { std::string s; return (input >> s) && ParseBagSlot(s, value); };
    uint32 rows = 0;
    auto row = [&](uint32 entry, uint64 amount, std::string const& action)
    {
        addon::Send(requester, "TBM:REMOTE_ROW|" + name + "|" + op + "|" + std::to_string(entry) +
            "|" + std::to_string(amount) + "|" + action);
        ++rows;
    };
    if (read && op != "plan" && op != "route" && (input >> extra))
        return fail("Unexpected arguments.");

    if (op == "mail" || op == "money" || op == "take" || op == "send")
    {
        GameObject* box = tbhost::town::FindNearestMailbox(bot);
        if (!box)
            return fail("Move the bot within reach of a mailbox.");
        if (op == "send")
        {
            uint64 guid;
            uint32 bag, index, count;
            if (!number(guid) || !slot(bag) || !slot(index) || !number(count) || (input >> extra))
                return fail("Select a stack to send.");
            uint16 const pos = uint16((bag << 8) | index);
            Item* item = CarriedSlot(bot, pos) ? bot->GetItemByPos(pos) : nullptr;
            if (!CurrentItem(bot, item, guid) || item->GetCount() != count ||
                !item->CanBeTraded(true, false) || tbhost::guild_orders::IsItemReservedForOrder(bot, item->GetEntry()))
                return fail("That stack has changed, is reserved or cannot be mailed.");
            WorldPackets::Mail::SendMail packet{ WorldPacket(CMSG_SEND_MAIL) };
            packet.Info.Mailbox = box->GetGUID();
            packet.Info.StationeryID = MAIL_STATIONERY_DEFAULT;
            packet.Info.SendMoney = 0;
            packet.Info.Cod = 0;
            packet.Info.Target = requester->GetName();
            packet.Info.Subject = "Delivery from " + name;
            WorldPackets::Mail::SendMail::StructSendMail::MailAttachment att;
            att.AttachPosition = 0;
            att.ItemGUID = item->GetGUID();
            packet.Info.Attachments.push_back(att);
            bot->GetSession()->HandleSendMail(packet);
            if (bot->GetItemByGuid(att.ItemGUID))
                return fail("Mail was refused. Check postage and the recipient's mailbox.");
            return ack();
        }
        uint64 id = 0, value = 0;
        if (!read && (!number(id) || !number(value) || (input >> extra)))
            return fail("Select a mail attachment.");
        for (auto const& mail : tbhost::town::GetMails(bot))
        {
            // Never authorize COD, delete mail or forward arbitrary text.
            if (mail.cod || mail.state == MAIL_STATE_DELETED || mail.deliverTime > std::time(nullptr) ||
                (!read && id != mail.messageId))
                continue;
            std::string const key = std::to_string(mail.messageId) + " ";
            if (mail.money)
            {
                if (read)
                    row(0, mail.money, "money " + key + std::to_string(mail.money));
                else if (op == "money" && value == mail.money &&
                    tbhost::town::TakeMailMoney(bot, box->GetGUID(), id, value))
                    return ack();
            }
            for (auto const& [guid, entry] : mail.items)
                if (Item* item = tbhost::town::GetMailItem(bot, guid))
                {
                    if (read)
                        row(entry, item->GetCount(), "take " + key + std::to_string(guid));
                    else if (op == "take" && value == guid &&
                        tbhost::town::TakeMailItem(bot, box->GetGUID(), id, guid))
                        return ack();
                }
        }
        if (!read)
            return fail("Mail unavailable or bag full. Refresh the inbox.");
    }
    else if (op == "equip")
    {
        for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
            if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
                row(item->GetEntry(), i, "enchant " + ItemArgs(item));
    }
    else if (op == "enchant")
    {
        uint64 guid;
        uint32 bag, index;
        if (!number(guid) || !slot(bag) || !slot(index) || (input >> extra))
            return fail("Select an item.");
        uint16 const pos = uint16((bag << 8) | index);
        Item* item = ((bag == INVENTORY_SLOT_BAG_0 && index < EQUIPMENT_SLOT_END) ||
            CarriedSlot(bot, pos)) ? bot->GetItemByPos(pos) : nullptr;
        if (!CurrentItem(bot, item, guid) || requester->GetTradeData())
            return fail("Refresh the item and close existing trades.");
        std::string code, detail;
        if (!trade::OpenWindow(requester, bot, code, detail))
            return addon::Err(requester, "remote", code, detail);
        WorldPackets::Trade::SetTradeItem packet{ WorldPacket(CMSG_SET_TRADE_ITEM) };
        packet.TradeSlot = TRADE_SLOT_NONTRADED;
        packet.PackSlot = uint8(bag);
        packet.ItemSlotInPack = uint8(index);
        bot->GetSession()->HandleSetTradeItemOpcode(packet);
        if (!bot->GetTradeData() || bot->GetTradeData()->GetItem(TRADE_SLOT_NONTRADED) != item)
            return fail("The trade refused this item.");
        return ack();
    }
    else if (op == "plan" || op == "team")
    {
        uint32 spell, sets;
        uint32 requested = 0, quantity = 0;
        uint64 buyerId = 0, price = 0, observed = 0;
        if (!number(spell) || !number(sets) || sets > 3 ||
            (!read && (!number(requested) || !number(buyerId) || !number(observed) ||
                !number(quantity) || !number(price))) || (input >> extra) ||
            !bot->HasActiveSpell(spell) || !IsCampSpell(spell))
            return fail("Select a learned camp spell and 1 to 3 sets.");
        std::vector<Player*> team{bot};
        for (Player* other : BotMgr::Instance().BotsOfMaster(requester->GetGUID()))
            if (other != bot && RemoteOwned(requester, other) && !RemoteBusy(other))
                team.push_back(other);
        SpellInfo const* info = sSpellMgr->GetSpellInfo(spell, DIFFICULTY_NONE);
        for (size_t i = 0; i < info->Reagent.size(); ++i)
        {
            if (info->Reagent[i] <= 0 || info->ReagentCount[i] <= 0)
                continue;
            uint32 const entry = uint32(info->Reagent[i]);
            if (!read && requested != entry)
                continue;
            uint32 const need = uint32(info->ReagentCount[i]) * sets;
            uint32 const own = CampStock(bot, bot, entry);
            uint64 total = own;
            std::string const prefix = name + "|plan|" + std::to_string(entry) + "|";
            for (Player* other : team)
            {
                if (other == bot)
                    continue;
                uint32 const stock = CampStock(other, bot, entry);
                total += stock;
                if (stock && read)
                    addon::Send(requester, "TBM:REMOTE_SOURCE|" + prefix + addon::Safe(other->GetName()) +
                        "|" + std::to_string(stock));
            }
            if (read)
                row(entry, need, "material " + std::to_string(own) + " " + std::to_string(total));
            // +1 lets the strict positive-number parser encode an empty stock.
            if (total >= need || (!read && observed != total + 1))
                continue;
            for (Player* buyer : team)
            {
                uint64 const guid = buyer->GetGUID().GetCounter();
                if (!read && buyerId != guid)
                    continue;
                CampOffer const quote = QuoteCampOrder(buyer, entry, uint32(need - total));
                if (!quote.vendor)
                    continue;
                if (!read)
                {
                    if (quote.quantity != quantity || quote.copper != price ||
                        !tbhost::town::BuyItemFromVendorSlot(buyer, quote.vendor, quote.slot, entry, quantity))
                        return fail("Purchase refused. Refresh the material plan.");
                    return ack();
                }
                std::string const action = "team " + std::to_string(spell) + " " + std::to_string(sets) +
                    " " + std::to_string(entry) + " " + std::to_string(guid) + " " + std::to_string(total + 1) +
                    " " + std::to_string(quote.quantity) + " " + std::to_string(quote.copper);
                addon::Send(requester, "TBM:REMOTE_QUOTE|" + prefix + addon::Safe(buyer->GetName()) + "|" + action);
                break;
            }
        }
        if (!read)
            return fail("Buyer, inventory or vendor changed. Refresh the material plan.");
        for (int32 tool : info->Totem)
            if (tool > 0)
                row(uint32(tool), 1, "tool " + std::to_string(bot->GetItemCount(uint32(tool), false)));
        for (uint16 category : info->TotemCategory)
            if (category)
                row(category, 1, bot->HasItemTotemCategory(category) ? "category 1" : "category 0");
    }
    else if (op == "supply" || op == "buy" || op == "route")
    {
        // In addition to provisions, list the reagents for known camp
        // spells. Rebuild the allow-list at buy time, never trust the UI.
        std::set<uint32> materials;
        for (auto const& known : bot->GetSpellMap())
            if (bot->HasActiveSpell(known.first) && IsCampSpell(known.first))
                for (int32 reagent : sSpellMgr->GetSpellInfo(known.first, DIFFICULTY_NONE)->Reagent)
                    if (reagent > 0)
                        materials.insert(uint32(reagent));
        uint32 entry = 0, target = 0, price = 0;
        if (op == "route" && (input >> extra) && (!PositiveNumber(extra, entry) || (input >> extra)))
            return fail("Choose a supply item or search for all provisions.");
        if (!read && (!number(entry) || !number(target) || !number(price) || (input >> extra)))
            return fail("Select a vendor bundle.");
        std::set<uint32> seen;
        // A route is guidance only. The existing town errand can train,
        // sell and recall; never start it just to locate a provision.
        std::list<Creature*> vendors;
        if (op == "route")
        {
            bot->GetCreatureListWithOptionsInGrid(vendors, 150.0f, FindCreatureOptions{});
            vendors.remove_if([bot](Creature* c)
            {
                return !c || !c->IsAlive() || !c->HasNpcFlag(UNIT_NPC_FLAG_VENDOR) ||
                    !bot->InSamePhase(c) || bot->IsHostileTo(c) || !bot->CanSeeOrDetect(c);
            });
            vendors.sort([bot](Creature* a, Creature* b) { return bot->GetDistance(a) < bot->GetDistance(b); });
        }
        else
            vendors = ai::ServiceCreaturesInReach(bot);
        for (Creature* candidate : vendors)
        {
            Creature* vendor = op == "route" ? candidate :
                tbhost::town::NpcIfCanInteract(bot, candidate->GetGUID(), UNIT_NPC_FLAG_VENDOR);
            VendorItemData const* stock = vendor ? vendor->GetVendorItems() : nullptr;
            if (!stock)
                continue;
            for (uint32 i = 0; i < stock->GetItemCount(); ++i)
            {
                VendorItem const* offer = stock->GetItem(i);
                if (!offer || offer->ExtendedCost || (entry && entry != offer->item) || seen.count(offer->item))
                    continue;
                ItemTemplate const* proto = sObjectMgr->GetItemTemplate(offer->item);
                if (!proto || (!materials.count(offer->item) && !IsProvision(proto)) ||
                    !proto->GetBuyPrice() || proto->GetBuyCount() > 200 ||
                    !tbhost::town::CheckVendorItemAllowed(bot, vendor, *offer))
                    continue;
                uint32 const bundle = proto->GetBuyCount();
                if (offer->maxcount && vendor->GetVendorItemCurrentCount(offer) < bundle)
                    continue;
                if (op == "route")
                {
                    seen.insert(offer->item);
                    DBCPosition2D pos{};
                    uint32 map = 0;
                    if (!DB2Manager::GetUiMapPosition(vendor->GetPositionX(), vendor->GetPositionY(),
                        vendor->GetPositionZ(), vendor->GetMapId(), vendor->GetAreaId(), 0, 0,
                        UI_MAP_SYSTEM_WORLD, true, &map, &pos) ||
                        !(pos.X >= 0 && pos.X <= 1 && pos.Y >= 0 && pos.Y <= 1))
                    {
                        map = 0;
                        pos = {};
                    }
                    std::string label = addon::Safe(vendor->GetNameForLocaleIdx(requester->GetSession()->GetSessionDbcLocale()));
                    if (label.empty() || label.size() > 100)
                        label = "#" + std::to_string(vendor->GetEntry());
                    // WoW world +X = north and +Y = west. Distances are
                    // relative to the selected bot, independent of facing.
                    row(offer->item, bundle, "guide " + std::to_string(uint32(bot->GetDistance(vendor))) + " " +
                        std::to_string(int32(vendor->GetPositionX() - bot->GetPositionX())) + " " +
                        std::to_string(int32(bot->GetPositionY() - vendor->GetPositionY())) + " " +
                        std::to_string(map) + " " + std::to_string(uint32(pos.X * 1000)) + " " +
                        std::to_string(uint32(pos.Y * 1000)) + " " + label);
                    continue;
                }
                uint32 const after = bot->GetItemCount(offer->item, false) + bundle;
                if (read)
                {
                    if (seen.insert(offer->item).second)
                        row(offer->item, bundle, "buy " + std::to_string(offer->item) + " " +
                            std::to_string(after) + " " + std::to_string(proto->GetBuyPrice()));
                }
                else if (after == target && price == proto->GetBuyPrice() &&
                    tbhost::town::BuyItemFromVendorSlot(bot, vendor, i, entry, bundle))
                    return ack();
            }
        }
        if (!read)
            return fail("Purchase refused. Check vendor, funds and stock.");
    }
    else if (op == "camp" || op == "cast" || op == "kit")
    {
        uint32 spell = 0;
        if (!read && (!number(spell) || !IsCampSpell(spell)))
            return fail("Choose a camp spell.");
        if (op == "cast")
        {
            if ((input >> extra) || !bot->HasActiveSpell(spell) ||
                bot->CastSpell(bot, spell) != SPELL_CAST_OK)
                return fail("Camp spell refused. Check reagents, cooldown and placement.");
            return ack();
        }
        if (read)
            for (auto const& known : bot->GetSpellMap())
                if (bot->HasActiveSpell(known.first) && IsCampSpell(known.first))
                    row(known.first, 0, "cast " + std::to_string(known.first));
        uint64 guid = 0;
        uint32 bag = 0, index = 0;
        if (!read && (!number(guid) || !slot(bag) || !slot(index) || (input >> extra)))
            return fail("Choose a camp kit.");
        Item* kit = nullptr;
        bot->ForEachItem(ItemSearchLocation::Inventory, [&](Item* item)
        {
            if (CarriedSlot(bot, item->GetPos()) && (read || (CurrentItem(bot, item, guid) &&
                item->GetBagSlot() == bag && item->GetSlot() == index)))
                for (ItemEffectEntry const* effect : item->GetTemplate()->Effects)
                    if (effect && effect->TriggerType == ITEM_SPELLTRIGGER_ON_USE && effect->SpellID > 0 &&
                        IsCampSpell(uint32(effect->SpellID)))
                    {
                        if (read)
                            row(uint32(effect->SpellID), item->GetEntry(),
                                "kit " + std::to_string(effect->SpellID) + " " + ItemArgs(item));
                        else if (uint32(effect->SpellID) == spell)
                            kit = item;
                    }
            return ItemSearchCallbackResult::Continue;
        });
        if (!read)
        {
            if (!kit || tbhost::guild_orders::IsItemReservedForOrder(bot, kit->GetEntry()))
                return fail("Kit unavailable or reserved.");
            WorldPackets::Spells::UseItem packet{ WorldPacket(CMSG_USE_ITEM) };
            packet.PackSlot = uint8(bag);
            packet.Slot = uint8(index);
            packet.CastItem = kit->GetGUID();
            packet.Cast.SpellID = int32(spell);
            bot->GetSession()->HandleUseItemOpcode(packet);
            // Item use is queued. Acknowledge the request, never report a completed placement.
            return ack();
        }
    }
    else
        return fail("Unknown remote operation.");
    addon::Send(requester, "TBM:REMOTE_END|" + name + "|" + op + "|" + std::to_string(rows));
}
} // namespace
