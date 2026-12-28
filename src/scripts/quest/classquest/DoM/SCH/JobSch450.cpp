#include "quest/classquest/ArrJobQuest.h"

using namespace Sapphire;

// In the Image of the Ancients
class JobSch450 : public ScriptAPI::ArrJobQuest
{
public:
  JobSch450() : ArrJobQuest( 66636 )
  {
    step( 0, Trigger::Talk, 1006757, { prompt( 0 ), dialogue( 1 ) } ).give( Counter::BH, 1 );
    step( 1, Trigger::Talk, 2002715, { dialogue( 3 ) } )
      .interact( 32 ).ambush( 1, { 4306019, 4374626, 4374627 } ).give( Counter::BL, 1 );
    step( 2, Trigger::Talk, 2002716, { dialogue( 5 ) } ).interact( 32 ).give( Counter::CH, 1 );
    step( 3, Trigger::Talk, 1003818, { prompt( 12 ), dialogue( 13 ) } ).give( Counter::CH, 1 ).rewardItem( "RITEM0" );
    step( 4, Trigger::Talk, 1004093, { prompt( 15 ), dialogue( 16 ) } ).give( Counter::CH, 1 ).rewardItem( "RITEM1" );
    step( 5, Trigger::Talk, 1000691, { prompt( 18 ), dialogue( 19 ) } ).give( Counter::CH, 1 ).rewardItem( "RITEM2" );
    step( 6, Trigger::Talk, 1000357, { prompt( 20 ), dialogue( 21 ) } ).rewardItem( "RITEM3" );
    step( SeqFinish, Trigger::Talk, 1006757, { rewards( 23 ) } );
  }
};

EXPOSE_SCRIPT( JobSch450 );
