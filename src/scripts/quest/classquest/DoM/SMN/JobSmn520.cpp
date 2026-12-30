#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Matter of Fact
class JobSmn520 : public ScriptAPI::QuestRoute
{
public:
  JobSmn520() : QuestRoute( 67637 )
  {
    step( 0, Trigger::Talk, 1006756, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014020, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1003931, { dialogue( 5 ) } ).count( Counter::AL, 3, 1 );
    step( 2, Trigger::Talk, 1004556, { dialogue( 7 ) } ).count( Counter::AL, 3, 2 );
    step( 2, Trigger::Talk, 1004506, { dialogue( 9 ) } ).count( Counter::AL, 3, 3 );
    step( 3, Trigger::Talk, 1014020, { dialogue( 16 ) } );
    step( 4, Trigger::Talk, 2005968, { dialogue( 24 ) } ).interact( 34 )
      .ambush( 1, { 5900123, 5900124, 5900125 } ).guardedBy( 5900128 );
    step( SeqFinish, Trigger::Talk, 1014028, { rewards( 32 ) } );
  }
};

EXPOSE_SCRIPT( JobSmn520 );
