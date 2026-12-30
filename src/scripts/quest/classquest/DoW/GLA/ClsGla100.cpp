#include "quest/QuestRoute.h"

using namespace Sapphire;

// Ul'dah's Most Wanted
class ClsGla100 : public ScriptAPI::QuestRoute
{
public:
  ClsGla100() : QuestRoute( 65797 )
  {
    step( 0, Trigger::Talk, 1001739, { prompt( 0 ) } );
    step( 1, Trigger::Talk, 1002296, { dialogue( 1 ) } ).ambush( 1, { 3976825, 3976826 } );
    step( 2, Trigger::Talk, 1002296, { dialogue( 2 ) } );
    step( 3, Trigger::Talk, 1001739, { dialogue( 3, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 4, Trigger::Talk, 2001426, { prompt( 5 ) } ).interact( 10 ).challenge( 19 );
    step( 4, Trigger::Talk, 1003945, { dialogue( 7 ) } ).withoutProgress();
    step( 5, Trigger::Talk, 1003945, { dialogue( 8 ) } );
    step( SeqFinish, Trigger::Talk, 1001739, { rewards( 9 ) } );
  }
};

EXPOSE_SCRIPT( ClsGla100 );
