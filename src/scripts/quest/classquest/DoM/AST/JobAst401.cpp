#include "quest/QuestRoute.h"

using namespace Sapphire;

// Slings and Arrows
class JobAst401 : public ScriptAPI::QuestRoute
{
public:
  JobAst401() : QuestRoute( 67552 )
  {
    step( 0, Trigger::Talk, 1014944, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1012222 );
    step( 2, Trigger::Talk, 1014946 );
    step( 3, Trigger::Talk, 1014947 ).count( Counter::AL, 3, 1 );
    step( 3, Trigger::Talk, 1003282 ).count( Counter::AL, 3, 2 );
    step( 3, Trigger::Talk, 1002680 ).count( Counter::AL, 3, 3 );
    step( 4, Trigger::Talk, 1014948 );
    step( 5, Trigger::Talk, 2006316, { prompt( 22 ) } ).challenge( 144 );
    step( SeqFinish, Trigger::Talk, 1012222, { rewards( 26 ) } );
  }
};

EXPOSE_SCRIPT( JobAst401 );
