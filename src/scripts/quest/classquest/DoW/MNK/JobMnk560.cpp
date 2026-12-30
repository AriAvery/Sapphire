#include "quest/QuestRoute.h"

using namespace Sapphire;

// Fight the Battle to Win
class JobMnk560 : public ScriptAPI::QuestRoute
{
public:
  JobMnk560() : QuestRoute( 67565 )
  {
    step( 0, Trigger::Talk, 1013971, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013999, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 2005966 ).interact( 1 )
      .ambush( 1, { 5900034, 5900035, 5900036 } ).countDefeats( Counter::AL, 0 );
    step( 3, Trigger::Talk, 1014001 );
    step( SeqFinish, Trigger::Talk, 1013971, { rewards( 16 ) } );
  }
};

EXPOSE_SCRIPT( JobMnk560 );
