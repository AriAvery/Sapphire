#include "quest/classquest/ArrJobQuest.h"

using namespace Sapphire;

// Proof Is the Pudding
class JobWar451 : public ScriptAPI::ArrJobQuest
{
public:
  JobWar451() : ArrJobQuest( 66589 )
  {
    step( 0, Trigger::Talk, 1006746, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002312, { dialogue( 4 ) } ).interact( 3 )
      .count( Counter::AL, 1, 1 ).ambush( 1, { 4296136 } ).guardedBy( 4296134 );
    step( SeqFinish, Trigger::Talk, 1006746, { rewards( 7 ), dialogue( 8 ) } );
  }
};

EXPOSE_SCRIPT( JobWar451 );
