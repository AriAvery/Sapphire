#include "quest/QuestRoute.h"

using namespace Sapphire;

// The First Flight of the Excelsior
class HeaVna701 : public ScriptAPI::QuestRoute
{
public:
  HeaVna701() : QuestRoute( 67199 )
  {
    step( 0, Trigger::Talk, 1012430, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1012431, { dialogue( 4 ) } );
    step( 2, Trigger::Talk, 1012430, { dialogue( 9, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).travel( 402, 5873901 );
    step( 3, Trigger::Territory, 402, { dialogue( 27, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 3, Trigger::Talk, 1012430, { dialogue( 17 ) } ).travel( 402, 5873901, true );
    step( 4, Trigger::Talk, 1012854, { dialogue( 38 ) } );
    step( SeqFinish, Trigger::Talk, 1012792, { rewards( 44 ) } );
  }
};

EXPOSE_SCRIPT( HeaVna701 );
