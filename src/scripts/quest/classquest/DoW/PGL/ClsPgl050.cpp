#include "quest/QuestRoute.h"

using namespace Sapphire;

// Harder than Rock
class ClsPgl050 : public ScriptAPI::QuestRoute
{
  static constexpr uint32_t firstStone = 2001541;
  static constexpr uint32_t bootshine = 53;
  static constexpr std::array< uint32_t, 4 > sprites{ 4068746, 4068756, 4068761, 4068766 };
  static constexpr std::array< Counter, 4 > markers{ Counter::AL, Counter::BH, Counter::BL, Counter::CH };

public:
  ClsPgl050() : QuestRoute( 66090 )
  {
    step( 0, Trigger::Talk, 1003817, { prompt( 0 ) } ).give( Counter::DH, 1 );
    step( 1, Trigger::Talk, 2001280 ).interact( 1 ).count( Counter::AH, 5, 1 ).give( Counter::BH, 1 );
    step( 1, Trigger::Talk, 2001281 ).interact( 1 ).count( Counter::AH, 5, 2 ).give( Counter::BH, 1 );
    step( 1, Trigger::Talk, 2001282 ).interact( 1 ).count( Counter::AH, 5, 3 ).give( Counter::BH, 1 );
    step( 1, Trigger::Talk, 2001283 ).interact( 1 ).count( Counter::AH, 5, 4 ).give( Counter::BH, 1 );
    step( 1, Trigger::Talk, 2001285 ).interact( 1 ).count( Counter::AH, 5, 5 ).give( Counter::BH, 1 );
    step( 2, Trigger::Talk, 1003817, { prompt( 11 ), dialogue( 12 ) } ).give( Counter::CL, 1 );
    for( size_t i = 0; i < sprites.size(); ++i )
      step( 3, Trigger::Hit, firstStone + i ).when( bootshine ).count( Counter::AH, 4, i + 1 )
        .mark( markers[ i ] ).ambush( i + 1, { sprites[ i ] } ).give( Counter::BH, 4 );
    step( SeqFinish, Trigger::Talk, 1003817, { rewards( 22 ) } );
  }

  void onEObjHit( World::Quest& quest, Entity::Player& player, uint64_t actor, uint32_t action ) override
  {
    if( quest.getSeq() != 3 || action != bootshine || actor < firstStone || actor >= firstStone + sprites.size() ||
        player.getTerritoryTypeId() != 140 )
      return;

    const auto index = actor - firstStone;
    auto zone = teriMgr().getTerritoryByGuId( player.getTerritoryId() );
    if( !zone || quest.getBitFlag8( index + 1 ) || player.getEventCount() ||
        zone->getActiveBNpcByLayoutIdAndTriggerOwner( sprites[ index ], player.getId() ) )
      return;

    // Scenes 14/16/18/20 only display a message. The hit spawns the sprite
    // even if the message is dismissed. Its defeat earns the journal credit.
    const auto layout = 4068717u + index;
    eventMgr().eventStart( player, ( 1ULL << 32 ) | layout, getId(), Event::EventHandler::ActionResult, 0, 0 );
    QuestRoute::onEObjHit( quest, player, actor, action );
    if( zone->getActiveBNpcByLayoutIdAndTriggerOwner( sprites[ index ], player.getId() ) )
      eventMgr().playQuestScene( player, getId(), 14 + 2 * index, NONE );
    else
      eventMgr().eventFinish( player, getId(), 0 );
  }
};

EXPOSE_SCRIPT( ClsPgl050 );
