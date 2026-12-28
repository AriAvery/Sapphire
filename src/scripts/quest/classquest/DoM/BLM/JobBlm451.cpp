#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Blood Must Flow
class JobBlm451 : public ScriptAPI::QuestRoute
{
public:
  JobBlm451() : QuestRoute( 66613 )
  {
    step( 0, Trigger::Talk, 1006753, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::UseItem, 2002434, { dialogue( 3 ) } ).count( Counter::AL, 3, 1 ).rewardItem( "RITEM0" );
    step( 1, Trigger::UseItem, 2002435, { dialogue( 4 ) } ).count( Counter::AL, 3, 2 ).rewardItem( "RITEM1" );
    step( 1, Trigger::UseItem, 2002436, { dialogue( 5 ) } ).count( Counter::AL, 3, 3 ).rewardItem( "RITEM2" );
    step( 2, Trigger::Talk, 1006753, { dialogue( 9 ) } );
    step( 3, Trigger::Talk, 2002537, { dialogue( 12 ) } ).interact( 32 ).ambush( 1, { 4308912, 4308913, 4308914, 4308915, 4308916 } );
    step( 4, Trigger::UseItem, 2002437, { dialogue( 16 ) } ).rewardItem( "RITEM3" );
    step( SeqFinish, Trigger::Talk, 1006753, { rewards( 18 ) } );
  }
};

EXPOSE_SCRIPT( JobBlm451 );
