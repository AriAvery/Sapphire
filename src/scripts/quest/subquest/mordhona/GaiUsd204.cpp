#include "quest/QuestRoute.h"

using namespace Sapphire;

// Labyrinth of the Ancients
class GaiUsd204 : public ScriptAPI::QuestRoute
{
public:
  GaiUsd204() : QuestRoute( 66738 )
  {
    step( 0, Trigger::Talk, 1007763, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002897, { dialogue( 3, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).interact( 12 ).restoreView();
    awaitDuty( 2 );
    step( 3, Trigger::Territory, 156, { dialogue( 4, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( SeqFinish, Trigger::Talk, 1007763, { rewards( 5 ) } );
  }
};

EXPOSE_SCRIPT( GaiUsd204 );
