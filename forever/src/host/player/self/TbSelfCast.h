#pragma once

#include "Define.h"
#include "ObjectGuid.h"
#include <vector>

class Player;

namespace TortoiseBots::self
{
enum class Result : uint8 { Ok, NotKnown, NotReady, Locked, OutOfRange, NotEnoughResource, InvalidTarget, Refused };
std::vector<uint32> Ranks(uint32 spell);
bool SelfBuffTrinketReady(Player const* player, uint8 slot);

class CastContext
{
public:
    explicit CastContext(Player* player) : _player(player) { }
    uint32 highest_known_rank(uint32 spell) const;
    bool Ready(uint32 spell) const;
    Result cast_spell(uint32 spell, ObjectGuid target, bool exactRank = false);
    Result use_item_by_slot(uint8 bag, uint8 slot);
    void start_attack(ObjectGuid target);
    void pet_attack(ObjectGuid target);

private:
    Player* _player;
};
}
