
#include "playerbot/playerbot.h"
#include "Action.h"
#include "Queue.h"

#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/SchoolSwitchCast.h"
#include "playerbot/policy/combat/SpellSchoolChoicePolicy.h"

#include <algorithm>

using namespace ai;


// Merges one request into the queue entry of the same spell: the one rule for a push and for the fold of two baskets
// already queued (a reload that turned the school switch off leaves a spell's plain and filler baskets side by side).
// Consumes `action` (the request basket and its node). `name` is the request's action name.
static void MergeIntoEntry(ActionBasket* basket, ActionBasket* action)
{
    std::string const name = action->getAction()->getName();
    bool const lender = action->getOrigin() == Origin::Trigger || action->getOrigin() == Origin::Default;
    // A loan lasts the tick that lent it: a request of a later tick ranks against the chain's own relevance and event,
    // not against a stale trigger's (the trigger that is still active lends again below, with its fresh event).
    if (basket->isLent() && basket->getLentTick() < action->getCreatedTick())
        basket->restoreLent();
    // A command or explicit order takes the entry against the chain's own relevance, not the transient loan's.
    if (basket->isLent() && (action->getOrigin() == Origin::Command || action->getOrigin() == Origin::Explicit))
        basket->restoreLent();
    // A chain, command or explicit request carries its own relevance and event: record them as the entry's own.
    if (!lender)
        basket->noteOwnRequest(action->getRelevance(), action->getEvent());
    if (basket->getRelevance() < action->getRelevance())
    {
        // A trigger or default request lends its relevance and event to a chain-owned entry only while it keeps
        // re-pushing (a tick without the refresh puts the chain's own back, Engine::RevalidateQueue).
        if (EntryKeepsChainOwnership(basket->getOrigin(), action->getOrigin()))
            basket->lend(action->getRelevance(), action->getEvent(), action->getCreatedTick());
        else
        {
            basket->setRelevance(action->getRelevance());
            basket->setEvent(action->getEvent());
            basket->clearLent();  // a non-lending owner (chain, order) replaced the loan: its payload and rank stay
        }
        // The higher-relevance request is the entry's, as if it had been pushed first (dev kept one node, the same
        // action either way). A leftover filler basket must not run its switch where the plain row asked this tick.
        if (name != basket->getAction()->getName())
        {
            delete basket->getAction();
            basket->setAction(action->getAction());
            basket->setSkipPrerequisites(action->isSkipPrerequisites());
        }
        // A chain request that outranks a trigger/default entry also starts the entry's expiry clock afresh.
        if (ChainTakesEntry(basket->getOrigin(), action->getOrigin()))
            basket->setCreatedMs(action->getCreatedMs());
        // A chain-owned entry stays the chain's when a trigger or default request outranks it: the trigger lends
        // its relevance while it is active, and the entry still outlives it once it goes quiet.
        if (!EntryKeepsChainOwnership(basket->getOrigin(), action->getOrigin()))
            basket->setOrigin(action->getOrigin(), action->getSource());
    }
    // A chain request (continuer, prerequisite, again, alternative) merging into a trigger or default entry
    // takes the entry over whatever the relevance: a lower-relevance continuer that lost above would leave
    // the entry on its trigger origin, and the next tick's revalidation drops it once that trigger is quiet
    // (stand pull: "pull start" clears its own condition, the chained "pull action" was dropped unrun). The
    // action a chain asked for stays until its normal expiry. The entry also takes the chain's relevance and
    // event: it is the chain's request now, so it must not keep the quiet trigger's higher rank and run ahead
    // of the work that ended it (a pull-end cleanup queued at that rank would lose a tie to the older entry).
    else if (ChainTakesEntry(basket->getOrigin(), action->getOrigin()))
    {
        basket->setRelevance(action->getRelevance());
        basket->setEvent(action->getEvent());
        // The chain's own request time starts the expiry clock: kept at the trigger entry's creation time, a
        // chain asked for at the end of its five seconds expires in the sweep before its first run (a delayed
        // "pull start" merges "pull action" into the old entry, then ends the turn). Only a chain takeover
        // resets it; a trigger or default observation that merges keeps the original cap.
        basket->setCreatedMs(action->getCreatedMs());
        basket->setOrigin(action->getOrigin(), action->getSource());
        basket->setLastSeenTick(action->getCreatedTick());
    }
    // A fresh request (trigger, default, alternative, continuer)
    // re-arms the prerequisites. The skip mark only belongs to the
    // PushAgain after a prerequisite: kept across ticks, every other
    // tick ran the action without its walk-up (out of reach, so
    // impossible) and a lower action such as follow ran instead.
    if (!action->isSkipPrerequisites())
        basket->clearSkipPrerequisites();
    // A trigger or default request that merges proves its condition is
    // current even when it loses on relevance; it does not extend the
    // entry's ms expiry, which stays the original request's cap.
    if (OriginObservesWorld(action->getOrigin()))
        basket->setLastSeenTick(action->getCreatedTick());
    if (basket->getAction() != action->getAction())
    {
        ActionNode *actionNode = action->getAction();
        if (actionNode)
            delete actionNode;
    }
    delete action;
}

void Queue::Push(ActionBasket *action)
{
	if (action)
    {
        // One entry per spell. With the switch off a kit's school-switch filler row is the plain "<spell>" row's cast, so the
        // two share its entry as dev's merge by name had them (a plain row that failed this tick does not leave the filler
        // retrying the same spell). With it on the filler may cast another school's nuke, so it keeps its own entry: the plain
        // row owns only its own basket, and when it cannot land (an immune main school) the filler still gets its turn.
        std::string const name = action->getAction()->getName();
        bool const switchOn = SchoolSwitchOn();
        std::string_view const entry = QueueEntry(name, switchOn);

        // One basket per entry, also right after a reload flipped the switch: the same spell then sits under both "<spell>
        // filler" and "<spell>", and the extra basket would let the cast be tried twice a tick for its lifetime. The later
        // basket folds into the first with the same merge rule a push uses (ownership, relevance, payload and expiry).
        ActionBasket* basket = nullptr;
        for (std::list<ActionBasket*>::iterator iter = actions.begin(); iter != actions.end();)
        {
            ActionBasket* queued = *iter;
            if (entry != QueueEntry(queued->getAction()->getName(), switchOn))
            {
                ++iter;
                continue;
            }
            if (!basket)
            {
                basket = queued;
                ++iter;
                continue;
            }
            iter = actions.erase(iter);
            // A folded basket's loan ends with the fold: it ranks by its own relevance and event like any other request.
            queued->restoreLent();
            uint32_t const queuedSeen = queued->getLastSeenTick();
            MergeIntoEntry(basket, queued);
            basket->setLastSeenTick(queuedSeen);
        }

        if (basket)
        {
            MergeIntoEntry(basket, action);
            return;
        }
		actions.push_back(action);
    }
}

void Queue::MarkLoan(std::string const& name, float ownRelevance, const Event& ownEvent, uint32_t tick)
{
    bool const switchOn = SchoolSwitchOn();
    std::string_view const entry = QueueEntry(name, switchOn);
    for (ActionBasket* basket : actions)
    {
        // Only the chain-owned requeue (an Again or other chain basket ranked above the chain's own) holds a loan.
        if (entry == QueueEntry(basket->getAction()->getName(), switchOn) && IsChainOrigin(basket->getOrigin()) &&
            basket->getRelevance() > ownRelevance)
        {
            basket->markLoan(ownRelevance, ownEvent, tick);
            return;
        }
    }
}

ActionNode* Queue::Pop(ActionBasket* action)
{
    ActionBasket* selection = action;
    if (selection == nullptr)
    {
        float max = -400;
        for (std::list<ActionBasket*>::iterator iter = actions.begin(); iter != actions.end(); iter++)
        {
            ActionBasket* basket = *iter;
            if (basket->getRelevance() > max)
            {
                max = basket->getRelevance();
                selection = basket;
            }
        }
    }

    if (selection != nullptr)
    {
        ActionNode* action = selection->getAction();
        actions.remove(selection);
        delete selection;
        return action;
    }

    return nullptr;
}

ActionBasket* Queue::Peek()
{
    float max = -400;
    ActionBasket* selection = NULL;
    for (std::list<ActionBasket*>::iterator iter = actions.begin(); iter != actions.end(); iter++)
    {
        ActionBasket* basket = *iter;
        if (basket->getRelevance() > max)
        {
            max = basket->getRelevance();
            selection = basket;
        }
    }
    return selection;
}

int Queue::Size()
{
	return actions.size();
}

void Queue::RemoveExpired()
{
    std::list<ActionBasket*> expired;
    uint32_t const nowMs = WorldTimer::getMSTime();
    for (std::list<ActionBasket*>::iterator iter = actions.begin(); iter != actions.end(); iter++)
    {
        ActionBasket* basket = *iter;
        if (sPlayerbotAIConfig.expireActionTime && basket->isExpired(nowMs, sPlayerbotAIConfig.expireActionTime))
            expired.push_back(basket);
    }

    for (std::list<ActionBasket*>::iterator iter = expired.begin(); iter != expired.end(); iter++)
    {
        ActionBasket* basket = *iter;
        actions.remove(basket);
        ActionNode* action = basket->getAction();
        if (action)
        {
            sLog.outDebug("Action %s is expired", action->getName().c_str());
            delete action;
        }
        delete basket;
    }
}

void Queue::Snapshot(std::vector<PendingAction>& out, size_t limit)
{
    out.clear();
    for (ActionBasket* basket : actions)
    {
        ActionNode* node = basket ? basket->getAction() : nullptr;
        if (!node)
            continue;
        out.push_back(PendingAction{ node->getName(), basket->getRelevance() });
    }
    std::sort(out.begin(), out.end(),
        [](PendingAction const& a, PendingAction const& b) { return a.relevance > b.relevance; });
    if (out.size() > limit)
        out.resize(limit);
}
