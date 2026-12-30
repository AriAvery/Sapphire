#include "quest/QuestRoute.h"

using namespace Sapphire;

// Conviction
class JobAst540 : public ScriptAPI::QuestRoute
{
public:
  JobAst540() : QuestRoute( 67558 )
  {
    step( 0, Trigger::Talk, 1012222, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1015168, { dialogue( 2 ) } );
    step( 2, Trigger::Hit, 1015169 ).when( 3595 ).count( Counter::AL, 3, 1 );
    step( 2, Trigger::Hit, 1015170 ).when( 3595 ).count( Counter::AL, 3, 2 );
    step( 2, Trigger::Hit, 1015171 ).when( 3595 ).count( Counter::AL, 3, 3 );
    step( 3, Trigger::Talk, 1015163 );
    step( 4, Trigger::Hit, 1015178 ).when( 3595 );
    step( SeqFinish, Trigger::Talk, 1012222, { rewards( 32 ) } );
  }
};

EXPOSE_SCRIPT( JobAst540 );
