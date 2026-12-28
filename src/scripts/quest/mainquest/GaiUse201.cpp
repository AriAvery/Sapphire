#include "quest/QuestRoute.h"

using namespace Sapphire;

// Still Waters
class GaiUse201 : public ScriptAPI::QuestRoute
{
public:
  GaiUse201() : QuestRoute( 66881 )
  {
    step( 0, Trigger::Talk, 1007724, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1008595, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1002058, { dialogue( 4 ) } );
    step( 3, Trigger::Talk, 1008595, { dialogue( 6 ) } );
    step( 4, Trigger::Talk, 1008596, { dialogue( 10, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1008597, { rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse201 );
