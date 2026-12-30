#include "quest/QuestRoute.h"

using namespace Sapphire;

// Breaking the Cycle
class HeaVnb102 : public ScriptAPI::QuestRoute
{
public:
  HeaVnb102() : QuestRoute( 67693 )
  {
    step( 0, Trigger::Talk, 1015979, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1015980, { dialogue( 3 ) } );
    step( 2, Trigger::Talk, 1011935, { dialogue( 5 ) } );
    step( SeqFinish, Trigger::Talk, 1015983, { rewards( 6 ) } );
  }
};

EXPOSE_SCRIPT( HeaVnb102 );
