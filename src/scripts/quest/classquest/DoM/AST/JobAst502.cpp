#include "quest/QuestRoute.h"

using namespace Sapphire;

// Sharlayan Ascending
class JobAst502 : public ScriptAPI::QuestRoute
{
public:
  JobAst502() : QuestRoute( 67556 )
  {
    step( 0, Trigger::Talk, 1015127, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006377 ).count( Counter::AL, 2, 1 );
    step( 1, Trigger::Talk, 1006376 ).count( Counter::AL, 2, 2 );
    step( 2, Trigger::Talk, 1012222 );
    step( 3, Trigger::Talk, 1015128 );
    step( 4, Trigger::Talk, 1015130 );
    step( 5, Trigger::Talk, 1015129 );
    step( SeqFinish, Trigger::Talk, 1012222, { rewards( 18 ) } );
  }
};

EXPOSE_SCRIPT( JobAst502 );
