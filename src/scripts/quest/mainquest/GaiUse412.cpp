#include "quest/QuestRoute.h"

using namespace Sapphire;

// Doman Connection
class GaiUse412 : public ScriptAPI::QuestRoute
{
public:
  GaiUse412() : QuestRoute( 65616 )
  {
    step( 0, Trigger::Talk, 1010017, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010020, { dialogue( 2, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).travel( 152, 5249405 );
    step( 2, Trigger::Talk, 1010021, { dialogue( 3 ) } );
    step( 3, Trigger::Range, 5099945 ).ambush( 1, { 5099974, 5099975, 5099976 } );
    step( SeqFinish, Trigger::Talk, 1010034, { rewards( 16 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse412 );
