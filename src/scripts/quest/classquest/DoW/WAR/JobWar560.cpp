#include "quest/QuestRoute.h"

using namespace Sapphire;

// Pirates of Shallow Water
class JobWar560 : public ScriptAPI::QuestRoute
{
public:
  JobWar560() : QuestRoute( 66132 )
  {
    step( 0, Trigger::Talk, 1013279, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013282, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1013287 );
    step( 3, Trigger::Talk, 1013292 )
      .ambush( 1, { 5871992, 5871993, 5871995, 5871996 } ).countDefeats( Counter::AL, 0 );
    step( 4, Trigger::Talk, 1013292 );
    step( 5, Trigger::Talk, 1013334 )
      .ambush( 1, { 5871999, 5872000, 5872001, 5872002 } ).countDefeats( Counter::AL, 0 );
    step( 6, Trigger::Talk, 1013334 );
    step( 7, Trigger::Talk, 1013338 )
      .ambush( 1, { 5872005, 5872007 } ).countDefeats( Counter::AL, 0 );
    step( 8, Trigger::Talk, 1013337 );
    step( SeqFinish, Trigger::Talk, 1013282, { rewards( 55 ) } );
  }
};

EXPOSE_SCRIPT( JobWar560 );
