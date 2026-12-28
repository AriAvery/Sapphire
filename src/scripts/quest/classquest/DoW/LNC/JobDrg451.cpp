#include "quest/classquest/ArrJobQuest.h"

using namespace Sapphire;

// Fatal Seduction
class JobDrg451 : public ScriptAPI::ArrJobQuest
{
public:
  JobDrg451() : ArrJobQuest( 66607 )
  {
    step( 0, Trigger::Talk, 1006748, { prompt( 0 ), dialogue( 1 ) } ).give( Counter::BH, 1 );
    step( 1, Trigger::Talk, 2002425, { dialogue( 3 ) } )
      .interact( 37 ).ambush( 1, { 4307786 } ).give( Counter::BH, 1 );
    step( SeqFinish, Trigger::Talk, 1006748, { prompt( 4 ), rewards( 5 ) } );
  }
};

EXPOSE_SCRIPT( JobDrg451 );
