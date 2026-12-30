#include "quest/QuestRoute.h"

using namespace Sapphire;

// Against the Dying of the Light
class HeaVnb107 : public ScriptAPI::QuestRoute
{
public:
  HeaVnb107() : QuestRoute( 67698 )
  {
    step( 0, Trigger::Talk, 1016008, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1012384, { dialogue( 6 ) } );
    step( 2, Trigger::Talk, 1016015, { dialogue( 20 ) } ).count( Counter::AL, 3, 1 );
    step( 2, Trigger::Talk, 1016018, { dialogue( 22 ) } ).count( Counter::AL, 3, 2 );
    step( 2, Trigger::Talk, 1016020, { dialogue( 24 ) } ).count( Counter::AL, 3, 3 );
    step( 3, Trigger::Talk, 1016028, { dialogue( 34 ) } );
    step( 4, Trigger::Talk, 1016031, { dialogue( 45 ) } );
    step( SeqFinish, Trigger::Talk, 1016008, { rewards( 55 ) } );
  }
};

EXPOSE_SCRIPT( HeaVnb107 );
