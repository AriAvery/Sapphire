#include "quest/QuestRoute.h"

using namespace Sapphire;

// Feather in the Cap
class JobAst560 : public ScriptAPI::QuestRoute
{
public:
  JobAst560() : QuestRoute( 67559 )
  {
    step( 0, Trigger::Talk, 1012222, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1015084, { dialogue( 2 ) } );
    step( 2, Trigger::Hit, 1015092 ).when( 3595 ).count( Counter::AL, 3, 1 );
    step( 2, Trigger::Hit, 1015093 ).when( 3595 ).count( Counter::AL, 3, 2 );
    step( 2, Trigger::Hit, 1015094 ).when( 3595 ).count( Counter::AL, 3, 3 );
    step( 3, Trigger::Talk, 1015087 );
    step( 4, Trigger::Talk, 1015095, { prompt( 22 ) } ).challenge( 121 );
    step( SeqFinish, Trigger::Talk, 1012222, { rewards( 28 ) } );
  }
};

EXPOSE_SCRIPT( JobAst560 );
