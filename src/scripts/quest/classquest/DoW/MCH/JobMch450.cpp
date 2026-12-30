#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Suppressive Strategy
class JobMch450 : public ScriptAPI::QuestRoute
{
public:
  JobMch450() : QuestRoute( 67237 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 2 ) } );
  }
};

EXPOSE_SCRIPT( JobMch450 );
