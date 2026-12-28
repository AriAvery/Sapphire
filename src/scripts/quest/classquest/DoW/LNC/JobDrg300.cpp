#include "quest/classquest/JobUnlockQuest.h"

using namespace Sapphire;

// Eye of the Dragon
class JobDrg300 : public ScriptAPI::JobUnlockQuest
{
public:
  JobDrg300() : JobUnlockQuest( 66603 )
  {
    step( 0, Trigger::Talk, 1000254, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006748, { dialogue( 2, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 2, Trigger::Talk, 1007564, { dialogue( 5 ) } );
    step( 3, Trigger::Talk, 1006375, { dialogue( 8 ) } );
    step( 4, Trigger::Talk, 1007564, { dialogue( 11 ) } );
    step( 5, Trigger::Talk, 2002420, { dialogue( 16, CONDITION_CUTSCENE | HIDE_UI ) } ).interact( 1 )
      .ambush( 1, { 4307738, 4307739 } ).guardedBy( 4307737 );
    step( SeqFinish, Trigger::Talk, 1006748, { rewards( 19 ), jobStone( 20 ) } );
  }
};

EXPOSE_SCRIPT( JobDrg300 );
