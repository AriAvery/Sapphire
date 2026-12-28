#include "quest/classquest/JobUnlockQuest.h"

using namespace Sapphire;

// A Song of Bards and Bowmen
class JobBrd300 : public ScriptAPI::JobUnlockQuest
{
public:
  JobBrd300() : JobUnlockQuest( 66621 )
  {
    step( 0, Trigger::Talk, 1000200, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006750, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1007834, { dialogue( 3 ) } );
    step( 3, Trigger::Talk, 2002364, { dialogue( 4 ) } ).interact( 1 ).give( Counter::BH, 1 );
    step( 4, Trigger::Talk, 1007834, { prompt( 7 ) } ).give( Counter::BH, 1 );
    step( SeqFinish, Trigger::Talk, 1006750, { prompt( 9 ), rewards( 10 ), jobStone( 11 ) } );
  }
};

EXPOSE_SCRIPT( JobBrd300 );
