#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Great Divide
class GaiUse301 : public ScriptAPI::QuestRoute
{
public:
  GaiUse301() : QuestRoute( 66978 )
  {
    step( 0, Trigger::Talk, 1008579, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1009239, { dialogue( 2, HIDE_HOTBAR | CONDITION_CUTSCENE ), dialogue( 6, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1008623, { rewards( 7 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse301 );
