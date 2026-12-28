#include "quest/QuestRoute.h"

using namespace Sapphire;

// Pier Review
class GaiUsc802 : public ScriptAPI::QuestRoute
{
public:
  GaiUsc802() : QuestRoute( 66562 )
  {
    step( 0, Trigger::Talk, 1006614, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006618, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1006621, { dialogue( 6 ) } );
    step( 3, Trigger::Talk, 2002452 ).interact( 1 ).give( Counter::BH, 1 );
    step( 4, Trigger::Talk, 2002453, { prompt( 20 ) } ).interact( 1 );
    step( 5, Trigger::Talk, 2002452 ).interact( 1 ).give( Counter::BH, 1 );
    step( 6, Trigger::Talk, 2002672, { prompt( 42 ) } ).interact( 1 );
    step( 7, Trigger::Talk, 2002452 ).interact( 1 ).give( Counter::BH, 1 );
    step( 8, Trigger::Talk, 2002673, { prompt( 64 ) } ).interact( 1 );
    step( 9, Trigger::Talk, 1006621, { dialogue( 75 ) } );
    step( SeqFinish, Trigger::Talk, 1006618, { rewards( 84 ) } );
  }
};

EXPOSE_SCRIPT( GaiUsc802 );
