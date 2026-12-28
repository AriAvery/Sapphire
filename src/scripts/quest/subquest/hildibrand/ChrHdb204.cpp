#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Three Collectors
class ChrHdb204 : public ScriptAPI::QuestRoute
{
public:
  ChrHdb204() : QuestRoute( 66854 )
  {
    step( 0, Trigger::Talk, 1008736, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1008739, { dialogue( 5, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 2, Trigger::Talk, 1008741, { dialogue( 12, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 3, Trigger::Talk, 1008746, { dialogue( 18, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 4, Trigger::Talk, 2003741, { dialogue( 23, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).interact( 12 );
    step( 5, Trigger::Talk, 1008752, { dialogue( 30 ), dialogue( 31, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    awaitDuty( 6 );
    step( 7, Trigger::Talk, 1008756, { dialogue( 40 ) } );
    step( SeqFinish, Trigger::Talk, 1008788, { rewards( 45, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( ChrHdb204 );
