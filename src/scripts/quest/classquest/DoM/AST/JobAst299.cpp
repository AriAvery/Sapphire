#include "quest/QuestRoute.h"

using namespace Sapphire;

// What's Your Sign
class JobAst299 : public ScriptAPI::QuestRoute
{
public:
  JobAst299() : QuestRoute( 67659 )
  {
    step( 0, Trigger::Talk, 1012222, { prompt( 0 ) } );
  }
};

EXPOSE_SCRIPT( JobAst299 );
