#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Defiant Ones
class JobBlm600 : public ScriptAPI::QuestRoute
{
public:
  JobBlm600() : QuestRoute( 67219 )
  {
    step( 0, Trigger::Talk, 1006752, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013066, { prompt( 2 ) } ).challenge( 126 );
    step( 2, Trigger::Territory, 145, { dialogue( 4 ) } );
    step( 3, Trigger::Talk, 1013187, { dialogue( 8 ) } );
    step( 4, Trigger::Talk, 1006753, { dialogue( 10 ) } ).count( Counter::AL, 3, 1 );
    step( 4, Trigger::Talk, 1013189, { dialogue( 11 ) } ).count( Counter::AL, 3, 2 );
    step( 4, Trigger::Talk, 1013188, { dialogue( 12 ) } ).count( Counter::AL, 3, 3 );
    step( SeqFinish, Trigger::Talk, 1006752, { rewards( 13 ) } );
  }
};

EXPOSE_SCRIPT( JobBlm600 );
