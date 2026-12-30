#include "quest/QuestRoute.h"

using namespace Sapphire;

// Blood on the Sands
class JobMch451 : public ScriptAPI::QuestRoute
{
public:
  JobMch451() : QuestRoute( 67238 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014769, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 2006262 ).interact( 1 );
    step( 3, Trigger::Talk, 1014770, { dialogue( 12 ) } );
    step( 4, Trigger::Talk, 1014772, { prompt( 15 ) } ).challenge( 117 );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 23 ) } );
  }
};

EXPOSE_SCRIPT( JobMch451 );
