#include "quest/QuestRoute.h"

using namespace Sapphire;

// If Wishes Were Horsebirds
class GaiUse207 : public ScriptAPI::QuestRoute
{
public:
  GaiUse207() : QuestRoute( 66887 )
  {
    step( 0, Trigger::Talk, 1008626, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1004096, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1008611, { dialogue( 4 ) } ).withoutProgress();
    step( 2, Trigger::UseItem, 1008611, { dialogue( 5 ) } );
    step( 3, Trigger::Talk, 1008611, { dialogue( 8 ) } );
    step( 4, Trigger::Talk, 1008632, { dialogue( 11 ) } );
    step( 5, Trigger::Talk, 1008626, { prompt( 14 ), dialogue( 15 ) } );
    step( SeqFinish, Trigger::Talk, 1008639, { rewards( 18 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse207 );
