#pragma once

#include <Action/Action.h>
#include <Actor/Player.h>
#include <Manager/TerritoryMgr.h>
#include <Script/NativeScriptApi.h>
#include <ScriptObject.h>
#include <Territory/Dungeon.h>
#include <Territory/InstanceContent.h>

namespace Sapphire::ScriptAPI
{
  class SlithyAction : public ActionScript
  {
  public:
    using ActionScript::ActionScript;

    void onExecute( World::Action::Action& action ) override
    {
      auto caster = action.getSourceChara();
      if( !caster || !caster->isAlive() )
        return;
      auto zone = Common::Service< World::Manager::TerritoryMgr >::ref().getTerritoryByGuId( caster->getTerritoryId() );
      auto instance = zone ? zone->getAsInstanceContent() : nullptr;
      if( !instance || instance->getInstanceContentId() != 30 )
        return;
      auto target = caster;
      if( action.getId() == 3219 )
      {
        // Toad is a zero-radius type 6 cast. Follow the selected player by ID.
        auto actor = caster->lookupTargetById( action.getTargetId(), false );
        target = actor ? actor->getAsChara() : nullptr;
      }
      instance->getDungeon().slithyAction( action.getId(), caster, target );
    }
  };
}
