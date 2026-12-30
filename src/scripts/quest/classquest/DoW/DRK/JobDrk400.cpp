#include "quest/QuestRoute.h"

using namespace Sapphire;

// Heroic Reprise
class JobDrk400 : public ScriptAPI::QuestRoute
{
public:
  JobDrk400() : QuestRoute( 67592 )
  {
    step( 0, Trigger::Talk, 1014890, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014894, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 2006295 ).interact( 50 )
      .ambush( 1, { 5923006, 5923007 } ).countDefeats( Counter::AL, 0 );
    step( 3, Trigger::Talk, 1014894, { dialogue( 9 ) } );
    step( 4, Trigger::Talk, 1014895, { dialogue( 10 ) } );
    step( 5, Trigger::Talk, 1014896, { prompt( 12 ) } ).challenge( 136 );
    step( 6, Trigger::Talk, 1015329, { dialogue( 16 ) } );
    step( 7, Trigger::Talk, 1003929, { dialogue( 17 ) } );
    step( 8, Trigger::Talk, 1014895, { dialogue( 19 ) } );
    step( SeqFinish, Trigger::Talk, 1014895, { rewards( 23 ) } );
  }
};

EXPOSE_SCRIPT( JobDrk400 );
