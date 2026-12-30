#include "quest/QuestRoute.h"

using namespace Sapphire;

// Build on the Stone
class GaiUse119 : public ScriptAPI::QuestRoute
{
public:
  GaiUse119() : QuestRoute( 66729 )
  {
    step( 0, Trigger::Talk, 1006693, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1007478, { prompt( 2 ), dialogue( 3 ), dialogue( 4, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 2, Trigger::Talk, 1007765, { dialogue( 6 ) } );
    step( SeqFinish, Trigger::Talk, 1007724, { dialogue( 8, HIDE_HOTBAR | CONDITION_CUTSCENE ), rewards( 9 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse119 );
