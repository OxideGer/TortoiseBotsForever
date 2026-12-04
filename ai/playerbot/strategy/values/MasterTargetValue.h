#pragma once
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/Value.h"
#include "../../../../runtime/CommandedGroupQuery.h"
#include "forever/src/host/run/TbRunFollowPure.h"

namespace ai
{
    class MasterTargetValue : public UnitCalculatedValue
	{
	public:
        MasterTargetValue(PlayerbotAI* ai, std::string name = "master target") : UnitCalculatedValue(ai, name) {}

        virtual Unit* Calculate() override
        {
            Player* const bot = ai->GetBot();
            ObjectGuid const runLead = bot ? TortoiseBots::BotCommands::BotLedRunLead(bot) : ObjectGuid::Empty;
            switch (TortoiseBots::run::ChooseMasterTarget(!runLead.IsEmpty(), runLead == (bot ? bot->GetGUID() : ObjectGuid::Empty)))
            {
                case TortoiseBots::run::MasterTarget::RunLead:
                    // A member of a live bot-led run follows the run's lead, whatever `.tb master` bound it to.
                    if (Unit* lead = ai->GetUnit(runLead); lead && lead->IsPlayer())
                        return lead;
                    break;
                case TortoiseBots::run::MasterTarget::Nobody:
                    // The run's lead: itself, never the commander the binding named.
                    return bot;
                case TortoiseBots::run::MasterTarget::GroupMaster:
                    break;
            }
            // A commanded bot follows its commander when the commander is in the world on the bot's map;
            // otherwise it follows the group master.
            if (bot && TortoiseBots::BotCommands::IsInCommandedGroup(bot))
            {
                Player* const commander = ai->GetMaster();
                if (commander && commander != bot && commander->IsInWorld() && commander->GetMapId() == bot->GetMapId())
                    return commander;
            }
            return ai->GetGroupMaster();
        }
    };
}
