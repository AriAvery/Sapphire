#include <Action/Action.h>
#include <Actor/Player.h>
#include <Manager/TerritoryMgr.h>
#include <Script/NativeScriptApi.h>
#include <ScriptObject.h>
#include <Territory/Dungeon.h>
#include <Territory/InstanceContent.h>

using namespace Sapphire;

class ActionSoulDouse : public ScriptAPI::ActionScript
{
public:
  ActionSoulDouse() : ActionScript( 3230 ) {}

  void onExecute( World::Action::Action& action ) override
  {
    auto caster = action.getSourceChara();
    if( !caster || !caster->isAlive() )
      return;
    auto actor = caster->lookupTargetById( action.getTargetId(), false );
    auto target = actor ? actor->getAsChara() : nullptr;
    // Row 3230 is a zero-radius type 6 cast. Resolve it against the
    // selected party member even if they moved during the cast.
    if( !target || caster->getTerritoryId() != target->getTerritoryId() )
      return;
    auto zone = Common::Service< World::Manager::TerritoryMgr >::ref().getTerritoryByGuId( caster->getTerritoryId() );
    if( auto instance = zone ? zone->getAsInstanceContent() : nullptr )
      if( instance->getInstanceContentId() == 30 )
        instance->getDungeon().applyDoom( caster, target );
  }
};

EXPOSE_SCRIPT( ActionSoulDouse );
