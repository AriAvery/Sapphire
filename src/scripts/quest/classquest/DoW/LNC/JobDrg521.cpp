#include "quest/QuestRoute.h"

using namespace Sapphire;

// Heart of Justice
class JobDrg521 : public ScriptAPI::QuestRoute
{
public:
  JobDrg521() : QuestRoute( 67227 )
  {
    step( 0, Trigger::Talk, 1013445, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013448, { dialogue( 2 ) } );
    step( SeqFinish, Trigger::Talk, 1006748, { rewards( 5 ) } );
  }
};

EXPOSE_SCRIPT( JobDrg521 );
