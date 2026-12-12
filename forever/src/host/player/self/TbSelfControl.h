#pragma once

#include <cstdint>
#include <string>
#include <string_view>

class Player;
namespace TortoiseBots::self
{
void Configure(bool lazy, bool continuous);
std::string Command(Player* player, bool lazy, std::string_view args);
void Forget(Player* player);
void Update(std::uint32_t diff);
}
