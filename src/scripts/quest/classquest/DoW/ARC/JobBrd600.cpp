#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Ballad of Oblivion
class JobBrd600 : public ScriptAPI::QuestRoute
{
public:
  JobBrd600() : QuestRoute( 67254 )
  {
    step( 0, Trigger::Talk, 1014265, { prompt( 0 ), dialogue( 1 ) } ).give( Counter::BH, 1 );
    step( 1, Trigger::Talk, 1014277, { dialogue( 4 ) } );
    step( 2, Trigger::Talk, 1014273, { dialogue( 6 ) } );
    step( 3, Trigger::Talk, 1014274, { prompt( 14 ) } ).challenge( 133 );
    step( 4, Trigger::Talk, 1014275, { dialogue( 16 ) } );
    step( 5, Trigger::Talk, 1014276, { dialogue( 21 ) } );
    step( SeqFinish, Trigger::Talk, 1006750, { rewards( 27 ) } );
  }
};

EXPOSE_SCRIPT( JobBrd600 );
