#include "quest/QuestRoute.h"

using namespace Sapphire;

// Ninja Assassin
class JobNin540 : public ScriptAPI::QuestRoute
{
public:
  JobNin540() : QuestRoute( 67221 )
  {
    step( 0, Trigger::Talk, 1010139, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013898, { dialogue( 2 ) } );
    step( 2, Trigger::Hit, 2005928 ).when( 2267 );
    step( 3, Trigger::Hit, 2005929 ).when( 2267 );
    step( 4, Trigger::Hit, 2005930 ).when( 2267 );
    step( 5, Trigger::Talk, 2005931 ).interact( 10 );
    step( 6, Trigger::Talk, 1013906, { prompt( 30 ) } ).challenge( 124 );
    step( 7, Trigger::Talk, 1013908, { dialogue( 34 ) } );
    step( SeqFinish, Trigger::Talk, 1010139, { rewards( 38 ) } );
  }
};

EXPOSE_SCRIPT( JobNin540 );
