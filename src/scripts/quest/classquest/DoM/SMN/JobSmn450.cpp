#include "quest/classquest/ArrJobQuest.h"

using namespace Sapphire;

// Allagan Attire
class JobSmn450 : public ScriptAPI::ArrJobQuest
{
public:
  JobSmn450() : ArrJobQuest( 66630 )
  {
    step( 0, Trigger::Talk, 1006756, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006725, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1006789, { dialogue( 3 ) } ).ambush( 1, { 4302657 } );
    step( 3, Trigger::Talk, 1006789, { dialogue( 4 ) } ).rewardItem( "RITEM0" );
    step( 4, Trigger::Talk, 1006790, { dialogue( 5 ) } ).ambush( 1, { 4302660 } );
    step( 5, Trigger::Talk, 1006790, { dialogue( 6 ) } ).rewardItem( "RITEM1" );
    step( 6, Trigger::Talk, 1006791, { dialogue( 7 ) } ).ambush( 1, { 4302665 } );
    step( 7, Trigger::Talk, 1006791, { dialogue( 8 ) } ).rewardItem( "RITEM2" );
    step( 8, Trigger::Talk, 1006725, { dialogue( 9 ) } ).rewardItem( "RITEM3" );
    step( SeqFinish, Trigger::Talk, 1006756, { rewards( 10 ) } );
  }
};

EXPOSE_SCRIPT( JobSmn450 );
