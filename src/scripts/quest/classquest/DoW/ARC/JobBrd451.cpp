#include "quest/classquest/ArrJobQuest.h"

using namespace Sapphire;

// Pieces of the Past
class JobBrd451 : public ScriptAPI::ArrJobQuest
{
public:
  JobBrd451() : ArrJobQuest( 66625 )
  {
    step( 0, Trigger::Talk, 1006750, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002527, { dialogue( 2 ) } ).interact( 1 ).count( Counter::AL, 4, 1 ).rewardItem( "RITEM0" );
    step( 1, Trigger::Talk, 2002528, { dialogue( 4 ) } ).interact( 1 ).count( Counter::AL, 4, 2 ).rewardItem( "RITEM1" );
    step( 1, Trigger::Talk, 2002529, { dialogue( 6 ) } ).interact( 1 ).count( Counter::AL, 4, 3 ).rewardItem( "RITEM2" );
    step( 1, Trigger::Talk, 2002530, { dialogue( 8 ) } ).interact( 1 ).count( Counter::AL, 4, 4 ).rewardItem( "RITEM3" );
    step( SeqFinish, Trigger::Talk, 1006750, { rewards( 10 ) } );
  }
};

EXPOSE_SCRIPT( JobBrd451 );
