// Autonomous profession grants, level-appropriate skill/rank growth, Classic trainer recipe
// catch-up and profession specialization branches for pool bots reaching level 5 (two primary
// professions + First Aid + Cooking). Pure selection, scaling and specialization rules live in
// host/TbAutoProfsPure.h and runtime/ProfessionSpecializationPolicy.h; this file applies them on
// the world thread.
#pragma once

#include <cstdint>

class Player;

namespace TortoiseBots
{
namespace autoprofs
{

// TortoiseBots.AutoProfessions (default 1), read by OnConfigLoad.
void LoadConfig();
bool Enabled();
bool TeachHireApprentice(Player* bot, std::uint32_t skillId);

// Grants missing primary pair + First Aid + Cooking, raises held professions' skill/ranks to fit
// the bot's level, and teaches eligible Classic tradeskill trainer recipes.
// Returns count of skills/recipes updated or taught.
std::uint32_t Sync(Player* bot, char const* why);

// May a trainer teach this row to the bot (TbAutoProfsPure.h TrainerPrimaryFitsPlan): false only for a pool bot, with
// AutoProfessions on, when the row starts a primary profession outside its pair. Read by the shared trainer check
// (tbhost::town::CanTeachTrainerSpellFor), so the trip, the probe and the visit agree.
bool TrainerRowFitsPlan(Player const* bot, std::uint32_t trainerSpellId);

} // namespace autoprofs
} // namespace TortoiseBots
