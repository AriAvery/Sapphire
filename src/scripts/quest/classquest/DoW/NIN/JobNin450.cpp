#include "quest/classquest/ArrJobQuest.h"

using namespace Sapphire;

// Tough Guys
class JobNin450 : public ScriptAPI::ArrJobQuest
{
public:
  JobNin450() : ArrJobQuest( 65768 )
  {
    step( 0, Trigger::Talk, 1010139, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010573, { dialogue( 3 ) } ).ambush( 1, { 5330180 } );
    step( 2, Trigger::Talk, 1010627, { dialogue( 7 ) } );
    step( 3, Trigger::Talk, 1010571, { dialogue( 9 ) } ).ambush( 1, { 5330182 } );
    step( 4, Trigger::Talk, 2005006, { dialogue( 13 ) } ).interact( 53 ).rewardItem( "RITEM0" );
    step( 5, Trigger::Talk, 1010575, { dialogue( 18 ) } ).ambush( 1, { 5330171 } );
    step( 6, Trigger::Talk, 2005007, { dialogue( 22 ) } ).interact( 53 ).rewardItem( "RITEM1" );
    step( 7, Trigger::Talk, 1010572, { dialogue( 27 ) } ).ambush( 1, { 5330175 } );
    step( 8, Trigger::Talk, 2005008, { dialogue( 31 ) } ).interact( 53 ).rewardItem( "RITEM2" );
    step( 9, Trigger::Talk, 1010574, { dialogue( 36 ) } ).ambush( 1, { 5330179 } );
    step( 10, Trigger::Talk, 2005009, { dialogue( 40 ) } ).interact( 53 ).rewardItem( "RITEM3" );
    step( SeqFinish, Trigger::Talk, 2004932, { rewards( 46 ), dialogue( 47 ) } ).interact( 13 );
  }
};

EXPOSE_SCRIPT( JobNin450 );
