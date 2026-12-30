#include "quest/QuestRoute.h"

using namespace Sapphire;

// Forbidden Knowledge
class HeaVna611 : public ScriptAPI::QuestRoute
{
public:
  HeaVna611() : QuestRoute( 67196 )
  {
    step( 0, Trigger::Talk, 1012138, { prompt( 0 ), dialogue( 1, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 1, Trigger::Talk, 1012138, { dialogue( 5 ) } );
    step( 2, Trigger::Talk, 1012426, { dialogue( 9 ) } ).travel( 399, 5865436 );
    step( 3, Trigger::Talk, 1012427, { dialogue( 13 ) } );
    awaitDuty( 4 );
    step( 5, Trigger::Territory, 399, { dialogue( 21, HIDE_HOTBAR | CONDITION_CUTSCENE ) } )
      .give( Counter::BH, 1 ).travel( 463, 5860263 );
    step( SeqFinish, Trigger::Talk, 1012138, { prompt( 25 ), rewards( 26 ) } );
  }
};

EXPOSE_SCRIPT( HeaVna611 );
