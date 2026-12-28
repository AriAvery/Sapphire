#include "quest/QuestRoute.h"

using namespace Sapphire;

// Best Laid Schemes
class GaiUse503 : public ScriptAPI::QuestRoute
{
public:
  GaiUse503() : QuestRoute( 65901 )
  {
    step( 0, Trigger::Talk, 1010849, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2005113 ).interact( 2 );
    step( 2, Trigger::Talk, 1010850, { prompt( 9 ), dialogue( 10 ) } );
    step( 3, Trigger::Talk, 1010853, { dialogue( 15 ) } );
    step( SeqFinish, Trigger::Talk, 1010891, { rewards( 16 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse503 );
