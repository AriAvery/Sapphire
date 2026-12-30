#include "quest/QuestRoute.h"

using namespace Sapphire;

// Quarantine
class JobSch520 : public ScriptAPI::QuestRoute
{
public:
  JobSch520() : QuestRoute( 67208 )
  {
    step( 0, Trigger::Talk, 1013135, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013137, { prompt( 5 ) } ).challenge( 113 );
    step( 2, Trigger::Talk, 2005520 ).interact( 1 ).give( Counter::BH, 1 );
    step( SeqFinish, Trigger::Talk, 1013135, { rewards( 9 ) } );
  }
};

EXPOSE_SCRIPT( JobSch520 );
