#include "quest/QuestRoute.h"

using namespace Sapphire;

// Hey Soul Crystal
class JobPld560 : public ScriptAPI::QuestRoute
{
public:
  JobPld560() : QuestRoute( 67571 )
  {
    step( 0, Trigger::Talk, 1014065, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1011922, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014067 );
    step( 3, Trigger::Talk, 2005986 ).interact( 1 );
    step( SeqFinish, Trigger::Talk, 1014068, { rewards( 12 ) } );
  }
};

EXPOSE_SCRIPT( JobPld560 );
