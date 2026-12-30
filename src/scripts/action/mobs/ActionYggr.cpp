#include <Action/Action.h>
#include <Actor/Player.h>
#include <Manager/TerritoryMgr.h>
#include <Script/NativeScriptApi.h>
#include <ScriptObject.h>
#include <Territory/Dungeon.h>
#include <Territory/InstanceContent.h>

using namespace Sapphire;

class ActionYggr : public ScriptAPI::ActionScript
{
public:
  ActionYggr() : ActionScript( 3168 ) {}

  void onExecute( World::Action::Action& action ) override
  {
    auto caster = action.getSourceChara();
    if( !caster )
      return;
    auto zone = Common::Service< World::Manager::TerritoryMgr >::ref().getTerritoryByGuId( caster->getTerritoryId() );
    if( auto instance = zone ? zone->getAsInstanceContent() : nullptr )
    {
      if( instance->getInstanceContentId() != 29 )
        return;
      const auto targetId = action.getTargetId();
      for( const auto& target : action.getHitCharas() )
      {
        if( target && target->getId() == targetId )
        {
          instance->getDungeon().startYggr( caster, target );
          break;
        }
      }
    }
  }
};

EXPOSE_SCRIPT( ActionYggr );
