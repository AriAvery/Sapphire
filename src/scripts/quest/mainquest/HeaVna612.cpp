#include "quest/QuestRoute.h"

using namespace Sapphire;

// An Eye for Aether
class HeaVna612 : public ScriptAPI::QuestRoute
{
public:
  HeaVna612() : QuestRoute( 67197 )
  {
    step( 0, Trigger::Talk, 1012138, { prompt( 0 ), dialogue( 1, HIDE_HOTBAR | CONDITION_CUTSCENE ), dialogue( 2 ) } ).travel( 399, 5865436 );
    step( 1, Trigger::Talk, 1012422, { dialogue( 5 ) } );
    step( 2, Trigger::Talk, 1012380, { dialogue( 7 ) } );
    step( SeqFinish, Trigger::Talk, 1013163, { rewards( 9 ) } );
  }
};

EXPOSE_SCRIPT( HeaVna612 );
