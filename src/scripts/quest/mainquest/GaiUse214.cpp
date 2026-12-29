#include "quest/QuestRoute.h"

using namespace Sapphire;

// Scouts in Distress
class GaiUse214 : public ScriptAPI::QuestRoute
{
public:
  GaiUse214() : QuestRoute( 66894 )
  {
    step( 0, Trigger::Talk, 1006614, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1008683, { dialogue( 2 ) } ).withoutProgress();
    step( 1, Trigger::UseItem, 1008683, { dialogue( 3 ) } );
    step( 2, Trigger::Range, 4628585 ).ambush( 1, { 4628586, 4628587, 4628588 } );
    step( 3, Trigger::Talk, 1008684 ).count( Counter::AL, 2, 1 );
    step( 3, Trigger::Talk, 1008685 ).count( Counter::AL, 2, 2 );
    step( SeqFinish, Trigger::Talk, 1006614, { prompt( 16 ), rewards( 17 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse214 );
