#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Impossible Girl
class JobNin520 : public ScriptAPI::QuestRoute
{
public:
  JobNin520() : QuestRoute( 67220 )
  {
    step( 0, Trigger::Talk, 1010139, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013893, { dialogue( 2 ) } ).give( Counter::BH, 3 );
    step( 2, Trigger::UseItem, 2005925 ).count( Counter::AL, 3, 1 )
      .ambush( 1, { 5895507, 5895508 } );
    step( 2, Trigger::UseItem, 2005926 ).count( Counter::AL, 3, 2 )
      .ambush( 3, { 5895509, 5895510 } );
    step( 2, Trigger::UseItem, 2005927 ).count( Counter::AL, 3, 3 )
      .ambush( 5, { 5895511, 5895513, 5953550 } );
    step( 3, Trigger::Talk, 1013896 );
    step( SeqFinish, Trigger::Talk, 1010139, { rewards( 31 ) } );
  }
};

EXPOSE_SCRIPT( JobNin520 );
