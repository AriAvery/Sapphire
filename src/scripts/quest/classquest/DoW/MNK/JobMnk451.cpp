#include "quest/classquest/ArrJobQuest.h"

using namespace Sapphire;

// Good Vibrations
class JobMnk451 : public ScriptAPI::ArrJobQuest
{
public:
  JobMnk451() : ArrJobQuest( 66601 )
  {
    step( 0, Trigger::Talk, 1006749, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1007875, { prompt( 2 ) } );
    step( 2, Trigger::Talk, 2002548, { dialogue( 3 ) } ).interact( 32 ).count( Counter::AL, 3, 1 ).rewardItem( "RITEM0" );
    step( 2, Trigger::Talk, 2002447, { dialogue( 5 ) } ).interact( 32 ).count( Counter::AL, 3, 2 ).rewardItem( "RITEM1" );
    step( 2, Trigger::Talk, 2002448, { dialogue( 7 ) } ).interact( 32 ).count( Counter::AL, 3, 3 ).rewardItem( "RITEM2" );
    step( 3, Trigger::Talk, 1007875, { dialogue( 9 ) } );
    step( 4, Trigger::Talk, 1007877, { dialogue( 11 ) } ).ambush( 1, { 4308653, 4308658, 4308682 } );
    step( 5, Trigger::Talk, 1007877, { dialogue( 18 ) } ).rewardItem( "RITEM3" );
    step( 6, Trigger::Talk, 1007875, { dialogue( 23 ) } );
    step( SeqFinish, Trigger::Talk, 1006749, { rewards( 28 ) } );
  }
};

EXPOSE_SCRIPT( JobMnk451 );
