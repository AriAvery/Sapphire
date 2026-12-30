#include "quest/QuestRoute.h"

using namespace Sapphire;

// Loved by the Sun
class JobAst500 : public ScriptAPI::QuestRoute
{
public:
  JobAst500() : QuestRoute( 67554 )
  {
    step( 0, Trigger::Talk, 1012222, { prompt( 0 ), dialogue( 1 ) } );
    step( SeqFinish, Trigger::Talk, 1014944, { rewards( 2 ) } );
  }
};

EXPOSE_SCRIPT( JobAst500 );
