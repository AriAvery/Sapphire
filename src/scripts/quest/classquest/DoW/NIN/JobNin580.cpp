#include "quest/QuestRoute.h"

using namespace Sapphire;

// Staying Alive
class JobNin580 : public ScriptAPI::QuestRoute
{
public:
  JobNin580() : QuestRoute( 67223 )
  {
    step( 0, Trigger::Talk, 1010139, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1001208, { dialogue( 2 ) } ).give( Counter::BH, 1 );
    step( 2, Trigger::UseItem, 2005934 );
    step( 3, Trigger::Talk, 2005935 ).interact( 1 );
    step( 4, Trigger::Talk, 1013912 );
    step( 5, Trigger::Talk, 2005938 ).interact( 1 )
      .ambush( 1, { 5895665, 5895666, 5895667 } ).countDefeats( Counter::AL, 0 );
    step( 6, Trigger::Talk, 1015302 );
    step( SeqFinish, Trigger::Talk, 1010139, { rewards( 56 ) } );
  }
};

EXPOSE_SCRIPT( JobNin580 );
