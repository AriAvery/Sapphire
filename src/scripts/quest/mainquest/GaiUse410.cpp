#include "quest/QuestRoute.h"

using namespace Sapphire;

// Tendrils of Intrigue
class GaiUse410 : public ScriptAPI::QuestRoute
{
public:
  GaiUse410() : QuestRoute( 65614 )
  {
    step( 0, Trigger::Talk, 1010191, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010191, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1009130, { dialogue( 4 ) } );
    step( 3, Trigger::Talk, 1000460, { dialogue( 6, HIDE_HOTBAR | DISABLE_SKIP ), dialogue( 7, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( 4, Trigger::Talk, 1009130, { dialogue( 8 ) } );
    step( SeqFinish, Trigger::Talk, 1010010, { rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse410 );
