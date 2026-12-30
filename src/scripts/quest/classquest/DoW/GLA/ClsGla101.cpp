#include "quest/QuestRoute.h"

using namespace Sapphire;

// Ul'dah's Most Wanted
class ClsGla101 : public ScriptAPI::QuestRoute
{
public:
  ClsGla101() : QuestRoute( 65824 )
  {
    step( 0, Trigger::Talk, 1001739, { prompt( 0 ) } );
    step( 1, Trigger::Talk, 1002296, { dialogue( 1 ) } ).ambush( 1, { 3976825, 3976826 } );
    step( 2, Trigger::Talk, 1002296, { dialogue( 4 ) } );
    step( 3, Trigger::Talk, 1001739, { dialogue( 5, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    // The alternate quest uses prompt 7 (sheet battle 49). Both variants
    // enter territory 253, which registers battle 19 in the 3.3 client.
    step( 4, Trigger::Talk, 2001756, { prompt( 7 ) } ).interact( 12 ).challenge( 19 );
    step( 4, Trigger::Talk, 1003945, { dialogue( 8 ) } ).withoutProgress();
    step( 5, Trigger::Talk, 1003945, { dialogue( 9 ) } );
    step( SeqFinish, Trigger::Talk, 1001739, { rewards( 10 ) } );
  }
};

EXPOSE_SCRIPT( ClsGla101 );
