#include "quest/QuestRoute.h"

using namespace Sapphire;

// Pushing the Brume
class JobMch520 : public ScriptAPI::QuestRoute
{
public:
  JobMch520() : QuestRoute( 67242 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2006269 ).interact( 1 ).count( Counter::AL, 3, 1 )
      .ambush( 1, { 5920915, 5920916 } );
    step( 1, Trigger::Talk, 2006270 ).interact( 1 ).count( Counter::AL, 3, 2 )
      .ambush( 3, { 5920917, 5920919 } );
    step( 1, Trigger::Talk, 2006271 ).interact( 1 ).count( Counter::AL, 3, 3 )
      .ambush( 5, { 5920920 } );
    step( 2, Trigger::Talk, 1014577 );
    step( 3, Trigger::Talk, 1014799 ).count( Counter::AL, 3, 1 );
    step( 3, Trigger::Talk, 1014800 ).count( Counter::AL, 3, 2 );
    step( 3, Trigger::Talk, 1014801 ).count( Counter::AL, 3, 3 );
    step( 4, Trigger::Talk, 1014577 );
    step( 5, Trigger::Talk, 2006272 ).interact( 1 );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 43 ) } );
  }
};

EXPOSE_SCRIPT( JobMch520 );
