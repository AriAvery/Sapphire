#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Fitting Tomestone
class JobSmn501 : public ScriptAPI::QuestRoute
{
public:
  JobSmn501() : QuestRoute( 67636 )
  {
    step( 0, Trigger::Talk, 1006756, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006725, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014018, { dialogue( 5 ) } );
    step( SeqFinish, Trigger::Talk, 1006756, { rewards( 8 ) } );
  }
};

EXPOSE_SCRIPT( JobSmn501 );
