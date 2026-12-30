#include "quest/QuestRoute.h"

using namespace Sapphire;

// When Gnaths Cry
class JobBrd560 : public ScriptAPI::QuestRoute
{
public:
  JobBrd560() : QuestRoute( 67252 )
  {
    step( 0, Trigger::Talk, 1014232, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014248, { prompt( 3 ) } ).challenge( 122 );
    step( 2, Trigger::Talk, 1014249, { dialogue( 7 ) } );
    step( SeqFinish, Trigger::Talk, 1014231, { rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( JobBrd560 );
