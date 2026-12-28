#include "quest/classquest/ArrJobQuest.h"

using namespace Sapphire;

// Looking the Part
class JobWar450 : public ScriptAPI::ArrJobQuest
{
public:
  JobWar450() : ArrJobQuest( 66588 )
  {
    step( 0, Trigger::Talk, 1006746, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002308, { dialogue( 4 ) } ).interact( 3 )
      .count( Counter::AL, 1, 1 ).ambush( 1, { 4295745 } ).guardedBy( 4295742 ).rewardItem( "RITEM0" );
    step( 1, Trigger::Talk, 2002309, { dialogue( 7 ) } ).interact( 3 )
      .count( Counter::BH, 1, 2 ).ambush( 3, { 4295782 } ).guardedBy( 4295779 ).rewardItem( "RITEM1" );
    step( 1, Trigger::Talk, 2002310, { dialogue( 10 ) } ).interact( 3 )
      .count( Counter::BL, 1, 3 ).ambush( 5, { 4295848 } ).guardedBy( 4295841 ).rewardItem( "RITEM2" );
    step( 2, Trigger::Talk, 1006746, { dialogue( 11 ) } );
    step( 3, Trigger::Talk, 1006746, { dialogue( 12 ) } );
    step( 4, Trigger::Talk, 2002311, { dialogue( 23 ) } ).interact( 3 )
      .count( Counter::AL, 1, 1 ).ambush( 1, { 4295706 } ).guardedBy( 4295699 ).rewardItem( "RITEM3" );
    step( SeqFinish, Trigger::Talk, 1006746, { rewards( 24 ) } );
  }
};

EXPOSE_SCRIPT( JobWar450 );
