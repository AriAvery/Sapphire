#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Lesson in Patience
class JobAst400 : public ScriptAPI::QuestRoute
{
public:
  JobAst400() : QuestRoute( 67551 )
  {
    step( 0, Trigger::Talk, 1012222, { prompt( 0 ), dialogue( 1 ) } );
    step( SeqFinish, Trigger::Talk, 1014944, { rewards( 2 ) } );
  }
};

EXPOSE_SCRIPT( JobAst400 );
