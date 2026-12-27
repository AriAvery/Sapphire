#include "quest/QuestRoute.h"

using namespace Sapphire;

// Labor of Love
class JobRel012 : public ScriptAPI::QuestRoute
{
public:
  JobRel012() : QuestRoute( 65894 )
  {
    step( 0, Trigger::Talk, 1006971, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006971, { prompt( 2 ), dialogue( 3 ) } ).deliver( { { 9542, 1 } } );
    awaitDuty( 2 );
    step( 3, Trigger::Talk, 1006971, { prompt( 4 ), dialogue( 5 ) } );
    awaitDuty( 4 );
    step( 5, Trigger::Talk, 1006971, { prompt( 6 ), dialogue( 7 ) } );
    step( 6, Trigger::Talk, 1006971, { prompt( 8 ), dialogue( 9 ) } ).deliver( { { 9512, 1, true }, { 9513, 1, true } } );
    step( SeqFinish, Trigger::Talk, 1006971, { prompt( 10 ), rewards( 11, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).deliver( { { 9539, 1 }, { 9540, 1 } } );
  }
};

EXPOSE_SCRIPT( JobRel012 );
