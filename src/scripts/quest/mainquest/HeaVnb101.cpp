#include "quest/QuestRoute.h"

using namespace Sapphire;

// An Uncertain Future
class HeaVnb101 : public ScriptAPI::QuestRoute
{
public:
  HeaVnb101() : QuestRoute( 67692 )
  {
    step( 0, Trigger::Talk, 1012857, { prompt( 0 ), dialogue( 1 ) } ).travel( 418, 5827491 );
    step( 1, Trigger::Talk, 1011223, { prompt( 2 ), dialogue( 3, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 2, Trigger::Talk, 1015978, { dialogue( 6 ) } );
    step( 3, Trigger::Talk, 1012326, { dialogue( 13 ) } );
    step( SeqFinish, Trigger::Talk, 1015978, { rewards( 20 ) } );
  }
};

EXPOSE_SCRIPT( HeaVnb101 );
