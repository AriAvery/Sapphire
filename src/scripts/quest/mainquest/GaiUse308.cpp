#include "quest/QuestRoute.h"
#include <StatusEffect/StatusEffect.h>

using namespace Sapphire;

// A Sylphlands Sting
class GaiUse308 : public ScriptAPI::QuestRoute
{
public:
  GaiUse308() : QuestRoute( 66985 )
  {
    step( 0, Trigger::Talk, 1009097, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1009100, { dialogue( 2 ) } ).count( Counter::AL, 3, 1 ).withoutProgress();
    step( 1, Trigger::UseItem, 1009100, { dialogue( 3 ) } ).count( Counter::AL, 3, 1 );
    step( 1, Trigger::Talk, 1009101, { dialogue( 5 ) } ).count( Counter::AL, 3, 2 ).withoutProgress();
    step( 1, Trigger::UseItem, 1009101, { dialogue( 6 ) } ).count( Counter::AL, 3, 2 );
    step( 1, Trigger::Talk, 1009102, { dialogue( 8 ) } ).count( Counter::AL, 3, 3 ).withoutProgress();
    step( 1, Trigger::UseItem, 1009102, { dialogue( 9 ) } ).count( Counter::AL, 3, 3 );
    step( 2, Trigger::Talk, 1009103, { dialogue( 12 ) } );
    step( 3, Trigger::Talk, 1009098, { dialogue( 21 ) } );
    step( 4, Trigger::Talk, 1009098, { dialogue( 27 ) } );
    step( 5, Trigger::Talk, 1009104, { dialogue( 33 ) } ).withoutProgress();
    step( 5, Trigger::UseItem, 1009104, { dialogue( 34 ) } );
    step( 6, Trigger::Talk, 1009099, { dialogue( 41 ) } );
    step( SeqFinish, Trigger::Talk, 1009100, { rewards( 46 ) } );
  }

  void onTalk( World::Quest& quest, Entity::Player& player, uint64_t target ) override
  {
    if( quest.getSeq() == 5 && ( target == 1009098 || target == 2004140 ) )
    {
      // Maxio can recast an expired enchantment. The flowers only extend a live one.
      const bool flower = target == 2004140;
      eventMgr().playQuestScene( player, getId(), flower ? 40 : 35, HIDE_HOTBAR,
        [ flower ]( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
        {
          if( result.errorCode == Common::EVENT_SCENE_SUCCESS && quest.getSeq() == 5 &&
              ( !flower || player.hasStatusEffect( Invisible ) ) )
            enchant( player );
        } );
      return;
    }
    QuestRoute::onTalk( quest, player, target );
  }

  void onEventItem( World::Quest& quest, Entity::Player& player, uint64_t target ) override
  {
    if( quest.getSeq() == 5 && target == 1009104 && !player.hasStatusEffect( Invisible ) )
      return;
    QuestRoute::onEventItem( quest, player, target );
  }

  void onSequenceChanged( World::Quest& quest, Entity::Player& player ) override
  {
    if( quest.getSeq() == 5 )
      enchant( player );
    else if( quest.getSeq() == 6 )
      player.removeSingleStatusEffectById( Invisible, player.getId() );
  }

private:
  static constexpr uint32_t Invisible = 416;

  static void enchant( Entity::Player& player )
  {
    player.removeSingleStatusEffectById( Invisible, player.getId() );
    auto self = player.getAsPlayer();
    player.addStatusEffect( std::make_shared< StatusEffect::StatusEffect >( Invisible, self, self, 35000, 3000 ) );
  }
};

EXPOSE_SCRIPT( GaiUse308 );
