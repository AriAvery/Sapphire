#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Time to Every Purpose
class GaiUse613 : public ScriptAPI::QuestRoute
{
public:
  GaiUse613() : QuestRoute( 65961 )
  {
    step( 0, Trigger::Talk, 1010897, { prompt( 0 ), dialogue( 1, HIDE_HOTBAR | CONDITION_CUTSCENE ), dialogue( 2 ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1010992, { rewards( 3 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse613 );
