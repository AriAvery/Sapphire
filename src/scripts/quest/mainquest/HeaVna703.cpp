#include "quest/QuestRoute.h"

using namespace Sapphire;

// In Node We Trust
class HeaVna703 : public ScriptAPI::QuestRoute
{
public:
  HeaVna703() : QuestRoute( 67201 )
  {
    step( 0, Trigger::Talk, 1012796, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014677, { dialogue( 8 ) } );
    step( 2, Trigger::Talk, 1012797, { dialogue( 14 ), dialogue( 15, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 3, Trigger::Talk, 2006363, { dialogue( 22, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).travel( 402, 5890159 );
    step( SeqFinish, Trigger::Talk, 1012802, { rewards( 30 ) } );
  }
};

EXPOSE_SCRIPT( HeaVna703 );
