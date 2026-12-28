#include "quest/classquest/ArrJobQuest.h"

using namespace Sapphire;

// Double Dragoon
class JobDrg450 : public ScriptAPI::ArrJobQuest
{
public:
  JobDrg450() : ArrJobQuest( 66606 )
  {
    step( 0, Trigger::Talk, 1006748, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002423, { dialogue( 2 ), dialogue( 3 ) } ).interact( 12 );
    step( 2, Trigger::Talk, 1006748, { dialogue( 4 ) } );
    step( 3, Trigger::Talk, 1007858, { dialogue( 5 ) } ).ambush( 1, { 4307767 } );
    step( 4, Trigger::Talk, 1007858, { dialogue( 6 ) } ).rewardItem( "RITEM0" );
    step( 5, Trigger::Talk, 1007859, { dialogue( 7 ) } ).ambush( 1, { 4307768 } );
    step( 6, Trigger::Talk, 1007859, { dialogue( 8 ) } ).rewardItem( "RITEM1" );
    step( 7, Trigger::Talk, 1007860, { dialogue( 9 ) } ).ambush( 1, { 4307769 } );
    step( 8, Trigger::Talk, 1007860, { dialogue( 10 ) } ).rewardItem( "RITEM2" );
    step( 9, Trigger::Talk, 1006748, { dialogue( 11 ) } ).give( Counter::BH, 1 );
    step( 10, Trigger::Talk, 2002424, { dialogue( 13 ) } )
      .interact( 37 ).ambush( 1, { 4307772 } ).give( Counter::BL, 1 );
    step( SeqFinish, Trigger::Talk, 1006748, { prompt( 14 ), rewards( 15 ) } );
  }
};

EXPOSE_SCRIPT( JobDrg450 );
