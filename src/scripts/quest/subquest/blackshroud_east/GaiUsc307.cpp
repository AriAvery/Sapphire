#include "quest/QuestRoute.h"

using namespace Sapphire;

// Crazy Enough to Work
class GaiUsc307 : public ScriptAPI::QuestRoute
{
public:
  GaiUsc307() : QuestRoute( 66510 )
  {
    step( 0, Trigger::Talk, 1006716, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002193, { dialogue( 3 ) } ).interact( 11 ).ambush( 1, { 4300660 } ).give( Counter::BL, 1 );
    step( 2, Trigger::Talk, 2002194, { dialogue( 4 ) } ).withoutProgress();
    step( 2, Trigger::Talk, 1006686, { dialogue( 6 ) } ).withoutProgress();
    step( 2, Trigger::UseItem, 2002194, { dialogue( 5 ) } ).give( Counter::BH, 1 );
    step( 3, Trigger::Talk, 1006686, { dialogue( 7 ) } ).give( Counter::BH, 1 );
    step( 4, Trigger::Talk, 2002195, { dialogue( 8 ) } ).withoutProgress();
    step( 4, Trigger::UseItem, 2002195, { dialogue( 9 ) } ).ambush( 1, { 4300668 } );
    step( SeqFinish, Trigger::Talk, 1006710, { prompt( 10 ), rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( GaiUsc307 );
