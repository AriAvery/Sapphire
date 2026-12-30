#include "quest/QuestRoute.h"

using namespace Sapphire;

// Rise of the Machinists
class JobMch600 : public ScriptAPI::QuestRoute
{
public:
  JobMch600() : QuestRoute( 67248 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014834, { dialogue( 2 ) } ).count( Counter::AL, 4, 1 );
    step( 1, Trigger::Talk, 1014835, { dialogue( 3 ) } ).count( Counter::AL, 4, 2 );
    step( 1, Trigger::Talk, 1014836, { dialogue( 4 ) } ).count( Counter::AL, 4, 3 );
    step( 1, Trigger::Talk, 1014837, { dialogue( 5 ) } ).count( Counter::AL, 4, 4 );
    step( 2, Trigger::Talk, 1014577, { dialogue( 6 ) } );
    step( 3, Trigger::Talk, 1014841, { prompt( 13 ) } ).challenge( 130 );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 27 ) } );
  }
};

EXPOSE_SCRIPT( JobMch600 );
