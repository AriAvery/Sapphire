#include "quest/QuestRoute.h"

using namespace Sapphire;

// Leaving Idyllshire
class HeaVna609 : public ScriptAPI::QuestRoute
{
public:
  HeaVna609() : QuestRoute( 67194 )
  {
    step( 0, Trigger::Talk, 1012097, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1012419, { dialogue( 4, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 1012421, { rewards( 7 ) } );
  }
};

EXPOSE_SCRIPT( HeaVna609 );
