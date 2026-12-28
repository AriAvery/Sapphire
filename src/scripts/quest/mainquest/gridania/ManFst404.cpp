#include "quest/QuestRoute.h"

using namespace Sapphire;

// Lady of the Vortex
class ManFst404 : public ScriptAPI::QuestRoute
{
public:
  ManFst404() : QuestRoute( 66055 )
  {
    step( 0, Trigger::Talk, 1006492, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).travel( 331, 4313619 );
    step( 0, Trigger::Talk, 1000106, { prompt( 2 ) } ).travel( 132, 4103392, true );
    step( 1, Trigger::Talk, 1007690, { dialogue( 3 ) } );
    step( 1, Trigger::Talk, 1006492, { prompt( 4 ) } ).travel( 331, 4313619, true );
    step( 1, Trigger::Talk, 1000106, { prompt( 5 ) } ).travel( 132, 4103392, true );
    step( 2, Trigger::Talk, 1007690, { dialogue( 6 ) } ).withoutProgress();
    step( 2, Trigger::Duty, 0 );
    step( 3, Trigger::Territory, 130, { dialogue( 7, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( 3, Trigger::Talk, 1006730, { dialogue( 7, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1006730, { rewards( 8 ) } );
    step( SeqFinish, Trigger::Talk, 1004433, { prompt( 9 ) } ).travel( 130, 4103351, true );
  }
};

EXPOSE_SCRIPT( ManFst404 );
