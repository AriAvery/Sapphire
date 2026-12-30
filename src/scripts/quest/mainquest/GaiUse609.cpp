#include "quest/QuestRoute.h"

using namespace Sapphire;

// An Unexpected Ambition
class GaiUse609 : public ScriptAPI::QuestRoute
{
public:
  GaiUse609() : QuestRoute( 65957 )
  {
    step( 0, Trigger::Talk, 1010897, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010980, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1000909, { dialogue( 4 ) } );
    step( 3, Trigger::Talk, 2005073, { dialogue( 6, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).interact( 41 );
    step( 4, Trigger::Talk, 1010981, { dialogue( 8 ) } );
    step( SeqFinish, Trigger::Talk, 1000909, { rewards( 10 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse609 );
