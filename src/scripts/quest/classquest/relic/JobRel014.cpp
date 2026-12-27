#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Treasured Mother
class JobRel014 : public ScriptAPI::QuestRoute
{
public:
  JobRel014() : QuestRoute( 65896 )
  {
    step( 0, Trigger::Talk, 1006981, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006981, { prompt( 2 ), dialogue( 3 ) } ).deliver( { { 9539, 1 }, { 9540, 1 }, { 9544, 1 } } );
    step( 2, Trigger::Talk, 1010811, { dialogue( 4 ) } );
    awaitDuty( 3 );
    step( 4, Trigger::Talk, 1010811, { prompt( 6 ), dialogue( 7 ) } );
    awaitDuty( 5 );
    step( 6, Trigger::Talk, 1010811, { prompt( 9 ), dialogue( 10, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( SeqFinish, Trigger::Talk, 1006981, { prompt( 11 ), rewards( 12 ) } ).deliver( { { 9516, 1, true }, { 9517, 1, true } } );
  }
};

EXPOSE_SCRIPT( JobRel014 );
