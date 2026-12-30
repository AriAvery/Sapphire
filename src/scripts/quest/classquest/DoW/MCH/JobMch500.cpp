#include "quest/QuestRoute.h"

using namespace Sapphire;

// Rage against the Machinists
class JobMch500 : public ScriptAPI::QuestRoute
{
public:
  JobMch500() : QuestRoute( 67239 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014775, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014776 );
    step( 3, Trigger::Hit, 1014777 ).when( 2872 ).count( Counter::AL, 3, 1 );
    step( 3, Trigger::Hit, 1014778 ).when( 2872 ).count( Counter::AL, 3, 2 );
    step( 3, Trigger::Hit, 1014779 ).when( 2872 ).count( Counter::AL, 3, 3 );
    step( 4, Trigger::Talk, 1014577 );
    step( 5, Trigger::Talk, 1014782 );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 21 ) } );
  }
};

EXPOSE_SCRIPT( JobMch500 );
