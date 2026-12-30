#include "quest/QuestRoute.h"

using namespace Sapphire;

// Big Sollerets to Fill
class JobPld540 : public ScriptAPI::QuestRoute
{
public:
  JobPld540() : QuestRoute( 67570 )
  {
    step( 0, Trigger::Talk, 1014054, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014055, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 2005983 ).interact( 1 ).count( Counter::AL, 2, 1 );
    step( 2, Trigger::Talk, 2005980 ).interact( 1 ).count( Counter::AL, 2, 2 );
    step( 3, Trigger::Talk, 1014055, { dialogue( 7 ) } );
    step( 4, Trigger::Talk, 2005981 ).interact( 1 );
    step( 5, Trigger::Talk, 2005982 ).interact( 1 );
    step( 6, Trigger::Talk, 1014058 )
      .ambush( 1, { 5900198, 5900199, 5900200 } ).countDefeats( Counter::AL, 0 );
    step( 7, Trigger::Talk, 1014059, { prompt( 24 ) } ).challenge( 140 );
    step( 8, Trigger::Talk, 1014064, { dialogue( 31 ) } );
    step( SeqFinish, Trigger::Talk, 1014065, { rewards( 32 ) } );
  }
};

EXPOSE_SCRIPT( JobPld540 );
