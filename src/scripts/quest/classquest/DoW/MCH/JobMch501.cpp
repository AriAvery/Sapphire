#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Power of a Tourney
class JobMch501 : public ScriptAPI::QuestRoute
{
public:
  JobMch501() : QuestRoute( 67240 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014784, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014784, { prompt( 7 ) } ).challenge( 129 );
    step( 3, Trigger::Talk, 1014788, { dialogue( 17 ) } );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 18 ) } );
  }
};

EXPOSE_SCRIPT( JobMch501 );
