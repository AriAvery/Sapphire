#include "quest/QuestRoute.h"

using namespace Sapphire;

// Trumped
class JobAst580 : public ScriptAPI::QuestRoute
{
public:
  JobAst580() : QuestRoute( 67560 )
  {
    step( 0, Trigger::Talk, 1012222, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1015181, { dialogue( 2 ) } );
    step( 2, Trigger::Hit, 1015190 ).when( 3595 );
    step( 3, Trigger::Hit, 1015191 ).when( 3595 );
    step( 4, Trigger::Hit, 1015192 ).when( 3595 );
    step( 5, Trigger::Talk, 2006415 ).interact( 1 )
      .ambush( 1, { 5940570, 5940571, 5940572 } ).countDefeats( Counter::AL, 0 );
    step( 6, Trigger::Talk, 1015197 );
    step( 7, Trigger::Talk, 1015181 );
    step( SeqFinish, Trigger::Talk, 1012222, { rewards( 64 ) } );
  }
};

EXPOSE_SCRIPT( JobAst580 );
