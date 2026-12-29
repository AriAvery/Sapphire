#include "quest/QuestRoute.h"

using namespace Sapphire;

// Rook Before You Reap
class JobMch400 : public ScriptAPI::QuestRoute
{
public:
  JobMch400() : QuestRoute( 67235 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 2 ) } );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 3 ) } );
  }
};

EXPOSE_SCRIPT( JobMch400 );
