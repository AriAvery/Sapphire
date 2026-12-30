#include <Action/Action.h>
#include <Actor/BNpc.h>
#include <ScriptObject.h>

using namespace Sapphire;

class ActionTailScrew : public ScriptAPI::ActionScript
{
public:
  ActionTailScrew() : ActionScript( 3060 ) {}

  void onExecute( World::Action::Action& action ) override
  {
    auto source = action.getSourceChara();
    auto karlabos = source ? source->getAsBNpc() : nullptr;
    auto target = action.getTargetChara();
    if( !karlabos || !target || karlabos->getBNpcBaseId() != 3258 ||
        karlabos->getTerritoryTypeId() != 387 || !karlabos->isAlive() ||
        !target->isAlive() || !target->getAsPlayer() ||
        !karlabos->isHostile( *target ) ||
        target->getTerritoryId() != karlabos->getTerritoryId() )
      return;

    const auto onePercent = target->getMaxHp() / 100;
    const auto floorHp = onePercent > 0 ? onePercent : 1u;
    const auto currentHp = target->getHp();
    if( currentHp <= floorHp )
      return;

    target->takeDamage( currentHp - floorHp, true, karlabos->getId() );
  }
};

EXPOSE_SCRIPT( ActionTailScrew );
