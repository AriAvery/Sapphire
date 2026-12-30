#include "quest/QuestRoute.h"

using namespace Sapphire;

// Medieval Espionage
class JobNin560 : public ScriptAPI::QuestRoute
{
public:
  JobNin560() : QuestRoute( 67222 )
  {
    step( 0, Trigger::Talk, 1010139, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1009943, { dialogue( 2 ) } );
    step( 2, Trigger::Range, 5905150 )
      .ambush( 1, { 5895583, 5895584, 5895585 } ).countDefeats( Counter::AL, 0 );
    step( 3, Trigger::Talk, 1013909 );
    step( 4, Trigger::Talk, 2005932 ).interact( 1 );
    step( SeqFinish, Trigger::Talk, 1010139, { rewards( 18 ) } );
  }
};

EXPOSE_SCRIPT( JobNin560 );
