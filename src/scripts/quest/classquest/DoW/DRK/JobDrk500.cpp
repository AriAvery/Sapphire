#include "quest/QuestRoute.h"

using namespace Sapphire;

// Our Answer
class JobDrk500 : public ScriptAPI::QuestRoute
{
public:
  JobDrk500() : QuestRoute( 67594 )
  {
    step( 0, Trigger::Talk, 1014890, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Say, 2006305 );
    step( 2, Trigger::Talk, 1015328, { dialogue( 3 ) } );
    step( 3, Trigger::Talk, 2006306 ).interact( 50 )
      .ambush( 1, { 5923003, 5923004, 5923005 } ).countDefeats( Counter::AL, 0 );
    step( 4, Trigger::Talk, 1014906, { dialogue( 13 ) } );
    step( 5, Trigger::Talk, 1014907, { prompt( 15 ) } ).challenge( 146 );
    step( SeqFinish, Trigger::Talk, 1014908, { rewards( 20 ) } );
  }
};

EXPOSE_SCRIPT( JobDrk500 );
