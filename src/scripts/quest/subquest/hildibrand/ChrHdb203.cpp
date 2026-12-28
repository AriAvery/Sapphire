#include "quest/QuestRoute.h"

using namespace Sapphire;

// Manderville Men
class ChrHdb203 : public ScriptAPI::QuestRoute
{
public:
  ChrHdb203() : QuestRoute( 66853 )
  {
    step( 0, Trigger::Talk, 1008722, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2003667, { dialogue( 11, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).interact( 1 ).give( Counter::BH, 1 ).restoreView();
    step( 2, Trigger::Talk, 1008730, { prompt( 21 ), dialogue( 22, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( SeqFinish, Trigger::Talk, 1008735, { rewards( 30, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( ChrHdb203 );
