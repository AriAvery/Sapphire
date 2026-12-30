#include "quest/QuestRoute.h"

using namespace Sapphire;

// Way Down in the Hole
class SubWil066 : public ScriptAPI::QuestRoute
{
public:
  SubWil066() : QuestRoute( 65856 )
  {
    step( 0, Trigger::Talk, 1001578, { prompt( 0 ), dialogue( 1 ) } ).give( Counter::BH, 1 );
    step( 1, Trigger::Talk, 1002947, { dialogue( 2 ) } ).give( Counter::CL, 4 );
    step( 2, Trigger::Talk, 1002948, { prompt( 3 ), dialogue( 4 ) } ).count( Counter::AH, 4, 1 ).spend( Counter::CL );
    step( 2, Trigger::Talk, 1002949, { prompt( 6 ), dialogue( 7 ) } ).count( Counter::AH, 4, 2 ).spend( Counter::CL );
    step( 2, Trigger::Talk, 1002950, { prompt( 9 ), dialogue( 10 ) } ).count( Counter::AH, 4, 3 ).spend( Counter::CL );
    step( 2, Trigger::Talk, 1002951, { prompt( 12 ), dialogue( 13 ) } ).count( Counter::AH, 4, 4 ).spend( Counter::CL );
    step( 2, Trigger::Talk, 1002947, { dialogue( 15 ) } ).withoutProgress();
    step( 3, Trigger::Talk, 1002947, { dialogue( 16, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 4, Trigger::Talk, 1002955, { prompt( 17 ) } ).challenge( 18 );
    step( 6, Trigger::Talk, 1002947, { dialogue( 27 ) } );
    step( SeqFinish, Trigger::Talk, 1001353, { rewards( 28 ) } );
  }

  void onTalk( World::Quest& quest, Entity::Player& player, uint64_t actorId ) override
  {
    // Wystan turns in scenes 2, 15 and 16. Scene 27 only moves his gaze.
    // 3.3 JobSch450 scene 22 consists solely of TurnTo and WaitForTurn on
    // the supplied event actor. The nested cue never advances that quest.
    constexpr uint32_t turn = 66636;
    auto talk = player.getEvent( getId() );
    if( actorId == 1002947 && quest.getSeq() == 6 && player.getEvent( turn ) )
      return;
    if( actorId != 1002947 || quest.getSeq() != 6 || !talk )
    {
      QuestRoute::onTalk( quest, player, actorId );
      return;
    }

    eventMgr().eventStart( player, talk->getActorId(), turn, Event::EventHandler::Nest, 0, 0,
      [ this, talk, actorId ]( Entity::Player& player, uint64_t )
      {
        if( player.getEvent( getId() ) != talk )
          return;
        const auto slot = player.getQuestIndex( static_cast< uint16_t >( getId() ) );
        if( slot >= 0 && player.getQuestByIndex( slot ).getSeq() == 6 )
          QuestRoute::onTalk( player.getQuestByIndex( slot ), player, actorId );
        eventMgr().checkEvent( player, getId() );
      } );
    eventMgr().playQuestScene( player, turn, 22, HIDE_HOTBAR );
  }

private:
  void completed( Entity::Player& player ) override
  {
    player.setRewardFlag( Common::UnlockEntry::InnRoom );
  }
};

EXPOSE_SCRIPT( SubWil066 );
