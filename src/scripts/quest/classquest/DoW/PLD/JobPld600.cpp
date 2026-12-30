#include "quest/QuestRoute.h"

using namespace Sapphire;

// This Little Sword of Mine
class JobPld600 : public ScriptAPI::QuestRoute
{
public:
  JobPld600() : QuestRoute( 67573 )
  {
    step( 0, Trigger::Talk, 1014092, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014094, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 2005990 ).interact( 1 );
    step( 3, Trigger::Talk, 1014096, { dialogue( 7 ) } );
    step( 4, Trigger::Talk, 1014097, { dialogue( 12 ) } );
    step( 5, Trigger::Talk, 1014099, { prompt( 18 ) } ).challenge( 125 );
    step( 6, Trigger::Talk, 1014102, { dialogue( 23 ) } );
    step( SeqFinish, Trigger::Talk, 1014103, { rewards( 26 ) } );
  }
};

EXPOSE_SCRIPT( JobPld600 );
