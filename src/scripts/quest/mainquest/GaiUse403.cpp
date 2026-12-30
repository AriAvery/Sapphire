#include "quest/QuestRoute.h"

using namespace Sapphire;

// Coming to Terms
class GaiUse403 : public ScriptAPI::QuestRoute
{
public:
  GaiUse403() : QuestRoute( 65590 )
  {
    step( 0, Trigger::Talk, 1010078, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1008969, { dialogue( 2 ), dialogue( 3, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 2, Trigger::Talk, 1006384, { dialogue( 5 ) } );
    step( SeqFinish, Trigger::Talk, 1007603, { dialogue( 7, HIDE_HOTBAR | DISABLE_SKIP ), rewards( 8, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).travel( 155, 5036025 );
  }
};

EXPOSE_SCRIPT( GaiUse403 );
