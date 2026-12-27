#include "quest/QuestRoute.h"

using namespace Sapphire;

// Kettle to the Mettle
class SubFst980 : public ScriptAPI::QuestRoute
{
public:
  SubFst980() : QuestRoute( 67206 )
  {
    step( 0, Trigger::Talk, 1008948, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1003075, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1003075, { prompt( 3 ), dialogue( 4, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).deliver( { { 7883, 50 } } );
    step( 3, Trigger::Talk, 1008948, { prompt( 5 ), dialogue( 6, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).deliver( { { 6268, 10 } } );
    awaitDuty( 4 );
    step( SeqFinish, Trigger::Talk, 1003075, { prompt( 7 ), rewards( 8, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( SubFst980 );
