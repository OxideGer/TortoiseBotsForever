#pragma once

#include <cstdint>

class Player;

namespace TortoiseBots::worldboss
{
void LoadConfig();
void Tick(std::uint32_t diff);
bool Holding(Player* bot);
bool IsResponder(Player const* bot);
}
