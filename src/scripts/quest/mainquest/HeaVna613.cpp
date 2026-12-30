#include "quest/QuestRoute.h"

using namespace Sapphire;

// Hour of Departure
class HeaVna613 : public ScriptAPI::QuestRoute
{
public:
  HeaVna613() : QuestRoute( 67198 )
  {
    step( 0, Trigger::Talk, 1012430, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013166, { dialogue( 9 ) } );
    step( 2, Trigger::Talk, 1013167, { dialogue( 17 ) } ).count( Counter::AL, 3, 1 );
    step( 2, Trigger::Talk, 1013161, { dialogue( 19 ) } ).count( Counter::AL, 3, 2 );
    step( 2, Trigger::Talk, 1012251, { dialogue( 21 ) } ).count( Counter::AL, 3, 3 );
    step( 3, Trigger::Talk, 1012397, { dialogue( 35, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).travel( 419, 5862287 );
    step( SeqFinish, Trigger::Talk, 1012430, { rewards( 50 ) } );
  }

  void onSequenceChanged( World::Quest& quest, Entity::Player& player ) override
  {
    // All three farewells can be made in any order before visiting Fortemps Manor.
    if( quest.getSeq() != 3 )
      return;
    auto manor = teriMgr().getTerritoryByTypeId( 433 );
    if( !manor )
      manor = teriMgr().createTerritoryInstance( 433 );
    auto point = Common::Service< InstanceObjectCache >::ref().getPopRangeInfo( 5851876 );
    if( manor && point )
      warpMgr().requestMoveTerritory( player, Common::WarpType::WARP_TYPE_NORMAL, manor->getGuId(),
                                      point->m_pos, point->m_rotation );
  }
};

EXPOSE_SCRIPT( HeaVna613 );
