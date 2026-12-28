#include "quest/QuestRoute.h"

using namespace Sapphire;

// In Pursuit of the Past
class GaiUsc101 : public ScriptAPI::QuestRoute
{
public:
  GaiUsc101() : QuestRoute( 66488 )
  {
    step( 0, Trigger::Talk, 1006467, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006444, { dialogue( 2, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 2, Trigger::Talk, 1006490, { dialogue( 3 ) } );
    step( 3, Trigger::Talk, 1006490, { dialogue( 6 ) } ).withoutProgress();
    step( 3, Trigger::Duty, 0 );
    step( 4, Trigger::Territory, 132, { dialogue( 7, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( 4, Trigger::Talk, 1006491, { dialogue( 7, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1006491, { rewards( 8 ) } );
    step( SeqFinish, Trigger::Talk, 1000106, { prompt( 9 ) } ).travel( 132, 4103392, true );
  }
};

EXPOSE_SCRIPT( GaiUsc101 );
