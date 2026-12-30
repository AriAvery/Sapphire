#include "quest/QuestRoute.h"

using namespace Sapphire;

// Rusted Steel
class JobMch581 : public ScriptAPI::QuestRoute
{
public:
  JobMch581() : QuestRoute( 67247 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014830, { dialogue( 2 ) } );
    step( 2, Trigger::Hit, 1014830 ).when( 2872 );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 22 ) } );
  }
};

EXPOSE_SCRIPT( JobMch581 );
