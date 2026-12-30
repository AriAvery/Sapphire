#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Flare for the Dramatic
class JobSmn600 : public ScriptAPI::QuestRoute
{
public:
  JobSmn600() : QuestRoute( 67641 )
  {
    step( 0, Trigger::Talk, 1014028, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014042, { prompt( 2 ) } ).challenge( 148 );
    step( 2, Trigger::Talk, 1014045, { dialogue( 7 ) } );
    step( SeqFinish, Trigger::Talk, 1014044, { rewards( 10 ) } );
  }
};

EXPOSE_SCRIPT( JobSmn600 );
