#include "quest/QuestRoute.h"

using namespace Sapphire;

// One Man's Trash
class JobRel005 : public ScriptAPI::QuestRoute
{
public:
  JobRel005() : QuestRoute( 66676 )
  {
    step( 0, Trigger::Talk, 1009381, { prompt( 0 ), dialogue( 1 ) } ).give( Counter::BH, 1 );
    step( SeqFinish, Trigger::Talk, 1006981, { prompt( 2 ), rewards( 3 ) } );
  }
};

EXPOSE_SCRIPT( JobRel005 );
