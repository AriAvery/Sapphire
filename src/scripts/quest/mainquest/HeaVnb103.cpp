#include "quest/QuestRoute.h"

using namespace Sapphire;

// Another Time, Another Place
class HeaVnb103 : public ScriptAPI::QuestRoute
{
public:
  HeaVnb103() : QuestRoute( 67694 )
  {
    step( 0, Trigger::Talk, 1015983, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1015987, { dialogue( 4 ) } );
    step( 2, Trigger::Talk, 2006605, { dialogue( 9, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).interact( 13 ).travel( 399, 6164974 );
    step( SeqFinish, Trigger::Talk, 1015992, { rewards( 13 ) } );
  }
};

EXPOSE_SCRIPT( HeaVnb103 );
