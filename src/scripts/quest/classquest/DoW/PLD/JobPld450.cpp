#include "quest/classquest/ArrJobQuest.h"

using namespace Sapphire;

// Poisoned Hearts
class JobPld450 : public ScriptAPI::ArrJobQuest
{
public:
  JobPld450() : ArrJobQuest( 66594 )
  {
    step( 0, Trigger::Talk, 1006747, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002348, { dialogue( 4 ) } ).interact( 1 )
      .count( Counter::AL, 1, 1 ).ambush( 1, { 4303129, 4303130 } ).guardedBy( 4303095 ).rewardItem( "RITEM0" );
    step( 1, Trigger::Talk, 2002349, { dialogue( 7 ) } ).interact( 1 )
      .count( Counter::BH, 1, 2 ).ambush( 3, { 4303134, 4303135 } ).guardedBy( 4303099 ).rewardItem( "RITEM1" );
    step( 1, Trigger::Talk, 2002350, { dialogue( 10 ) } ).interact( 1 )
      .count( Counter::BL, 1, 3 ).ambush( 5, { 4303138, 4303140 } ).guardedBy( 4303103 ).rewardItem( "RITEM2" );
    step( 1, Trigger::Talk, 2002351, { dialogue( 13 ) } ).interact( 1 )
      .count( Counter::CH, 1, 4 ).ambush( 7, { 4303142, 4303143 } ).guardedBy( 4303106 ).rewardItem( "RITEM3" );
    step( SeqFinish, Trigger::Talk, 1006747, { rewards( 14 ) } );
  }
};

EXPOSE_SCRIPT( JobPld450 );
