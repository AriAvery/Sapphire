#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Ponze of Flesh
class JobRel011 : public ScriptAPI::QuestRoute
{
public:
  JobRel011() : QuestRoute( 65893 )
  {
    step( 0, Trigger::Talk, 1010809, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010809, { prompt( 2 ), dialogue( 3 ) } ).deliver( { { 9539, 1 }, { 9540, 1 }, { 9538, 1 } } );
    awaitDuty( 2 );
    step( 3, Trigger::Talk, 1010809, { prompt( 4 ), dialogue( 5 ) } );
    awaitDuty( 4 );
    step( 5, Trigger::Talk, 1010809, { prompt( 6 ), dialogue( 7 ) } );
    step( SeqFinish, Trigger::Talk, 1010809, { prompt( 8 ), rewards( 9, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).deliver( { { 9510, 1, true }, { 9511, 1, true } } );
  }
};

EXPOSE_SCRIPT( JobRel011 );
