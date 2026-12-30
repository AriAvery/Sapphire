#include "quest/QuestRoute.h"

using namespace Sapphire;

// Forward, the Royal Marines
class JobSch600 : public ScriptAPI::QuestRoute
{
public:
  JobSch600() : QuestRoute( 67212 )
  {
    step( 0, Trigger::Talk, 1013135, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2005528, { dialogue( 2 ) } ).interact( 1 );
    step( 2, Trigger::Talk, 2005529, { dialogue( 5 ) } ).interact( 1 );
    step( 3, Trigger::Talk, 1013143, { prompt( 8 ) } ).challenge( 135 );
    step( 4, Trigger::Talk, 1013146, { dialogue( 14 ) } ).count( Counter::AL, 4, 1 );
    step( 4, Trigger::Talk, 1013147, { dialogue( 15 ) } ).count( Counter::AL, 4, 2 );
    step( 4, Trigger::Talk, 1013148, { dialogue( 16 ) } ).count( Counter::AL, 4, 3 );
    step( 4, Trigger::Talk, 1013198, { dialogue( 17 ) } ).count( Counter::AL, 4, 4 );
    step( SeqFinish, Trigger::Talk, 1013199, { rewards( 21 ) } );
  }
};

EXPOSE_SCRIPT( JobSch600 );
