#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Knight and the Maiden Fair
class JobDrk520 : public ScriptAPI::QuestRoute
{
public:
  JobDrk520() : QuestRoute( 67596 )
  {
    step( 0, Trigger::Talk, 1013969, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013970, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1015034 );
    step( 3, Trigger::Kill, 4812 ).when( 3495 ).count( Counter::AL, 3 );
    step( 4, Trigger::Talk, 1015033 );
    step( 5, Trigger::Talk, 2006342 ).interact( 1 )
      .ambush( 1, { 5930952, 5930953, 5930954 } ).countDefeats( Counter::AL, 0 );
    step( 6, Trigger::Talk, 1015036 );
    step( SeqFinish, Trigger::Talk, 1013969, { rewards( 37 ) } );
  }
};

EXPOSE_SCRIPT( JobDrk520 );
