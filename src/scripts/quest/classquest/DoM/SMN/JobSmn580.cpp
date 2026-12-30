#include "quest/QuestRoute.h"

using namespace Sapphire;

// I Could Have Tranced All Night
class JobSmn580 : public ScriptAPI::QuestRoute
{
public:
  JobSmn580() : QuestRoute( 67640 )
  {
    step( 0, Trigger::Talk, 1014028, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006756, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014028, { dialogue( 4 ) } );
    step( 3, Trigger::Talk, 1014038, { prompt( 7 ) } ).challenge( 149 );
    step( SeqFinish, Trigger::Talk, 1014028, { rewards( 13 ) } );
  }
};

EXPOSE_SCRIPT( JobSmn580 );
