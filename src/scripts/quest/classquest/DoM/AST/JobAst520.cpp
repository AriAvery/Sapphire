#include "quest/QuestRoute.h"

using namespace Sapphire;

// Empty Nest
class JobAst520 : public ScriptAPI::QuestRoute
{
public:
  JobAst520() : QuestRoute( 67557 )
  {
    step( 0, Trigger::Talk, 1012222, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1015142, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1015145 );
    step( 3, Trigger::Hit, 1015146 ).when( 3595 );
    step( 4, Trigger::Range, 5938833 )
      .ambush( 1, { 5938837, 5938838, 5938839 } ).countDefeats( Counter::AL, 0 );
    step( 5, Trigger::Hit, 1015147 ).when( 3595 );
    step( 6, Trigger::Talk, 1015142 );
    step( 7, Trigger::Talk, 1015149 );
    step( 8, Trigger::Talk, 1015151 );
    step( SeqFinish, Trigger::Talk, 1012222, { rewards( 50 ) } );
  }
};

EXPOSE_SCRIPT( JobAst520 );
