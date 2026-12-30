#include <Action/Action.h>
#include <Actor/BNpc.h>
#include <ScriptObject.h>

using namespace Sapphire;

class ActionLastSupper : public ScriptAPI::ActionScript
{
public:
  ActionLastSupper() : ActionScript( 1348 ) {}

  void onExecute( World::Action::Action& action ) override
  {
    auto tristan = action.getSourceChara()->getAsBNpc();
    auto target = action.getTargetChara();
    auto belias = target ? target->getAsBNpc() : nullptr;
    if( !tristan || !belias || tristan->getBNpcBaseId() != 2218 || belias->getBNpcBaseId() != 2219 ||
        !tristan->isAlive() || !belias->isAlive() || tristan->getTerritoryId() != belias->getTerritoryId() )
      return;

    // Last Supper consumes only the HP remaining at impact. A player can
    // finish Belias during the warning to deny Tristan the heal.
    const auto remaining = belias->getHp();
    belias->takeDamage( remaining, true, tristan->getId() );
    tristan->heal( remaining );
  }
};

EXPOSE_SCRIPT( ActionLastSupper );
