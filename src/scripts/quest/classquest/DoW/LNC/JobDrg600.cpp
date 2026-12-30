#include "quest/QuestRoute.h"

using namespace Sapphire;

// Dragoon's Fate
class JobDrg600 : public ScriptAPI::QuestRoute
{
public:
  JobDrg600() : QuestRoute( 67231 )
  {
    step( 0, Trigger::Talk, 1006748, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013483, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1013485, { dialogue( 3 ) } );
    step( 3, Trigger::Talk, 1013489, { dialogue( 10 ) } );
    step( 4, Trigger::Talk, 1013494, { prompt( 22 ) } ).challenge( 142 );
    step( SeqFinish, Trigger::Talk, 1013494, { rewards( 32 ) } );
  }
};

EXPOSE_SCRIPT( JobDrg600 );
