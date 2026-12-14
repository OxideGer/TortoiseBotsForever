#pragma once
// Opening a container in a bot's bags (a clam, a quest pouch, a picked lockbox) and taking what is in it.

class Item;
class Player;

namespace TortoiseBots::ext
{
// Through the core's open and loot handlers. True when something was taken; an emptied container is gone afterwards, so `item`
// must not be read again. False when it is locked or wrapped, the bot cannot loot now, or its bags have no room.
bool OpenBagItem(Player* bot, Item* item);
}
