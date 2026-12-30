#include "quest/QuestRoute.h"

using namespace Sapphire;

// In Memory of Moenbryda
class GaiUse508 : public ScriptAPI::QuestRoute
{
public:
  GaiUse508() : QuestRoute( 65965 )
  {
    step( 0, Trigger::Talk, 1011000, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2005045, { dialogue( 6, HIDE_HOTBAR | CONDITION_CUTSCENE ), dialogue( 7, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).interact( 1 );
    step( SeqFinish, Trigger::Talk, 1010897, { rewards( 13 ), dialogue( 14, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
  }
};

EXPOSE_SCRIPT( GaiUse508 );
