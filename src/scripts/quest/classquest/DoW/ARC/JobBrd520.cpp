#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Stiff and the Spent
class JobBrd520 : public ScriptAPI::QuestRoute
{
public:
  JobBrd520() : QuestRoute( 67250 )
  {
    step( 0, Trigger::Talk, 1014208, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014215, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014217 );
    step( 3, Trigger::Talk, 2006300 ).interact( 1 )
      .ambush( 1, { 5909804, 5909805 } ).countDefeats( Counter::AL, 0 );
    step( 4, Trigger::Talk, 1014218 );
    step( SeqFinish, Trigger::Talk, 1014216, { rewards( 31 ) } );
  }
};

EXPOSE_SCRIPT( JobBrd520 );
