#include "quest/QuestRoute.h"

using namespace Sapphire;

// Scattered Scions
class GaiUse309 : public ScriptAPI::QuestRoute
{
public:
  GaiUse309() : QuestRoute( 66986 )
  {
    step( 0, Trigger::Talk, 1009100, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1009114, { dialogue( 5 ) } ).ambush( 1, { 4868005 } );
    step( 2, Trigger::Talk, 1009114, { dialogue( 7 ) } );
    step( 3, Trigger::Talk, 1009105, { dialogue( 12 ) } );
    step( 4, Trigger::Talk, 1009113, { dialogue( 15 ) } ).count( Counter::AL, 2, 1 ).withoutProgress();
    step( 4, Trigger::UseItem, 1009113, { dialogue( 16 ) } ).count( Counter::AL, 2, 1 ).ambush( 1, { 4868006 } );
    step( 4, Trigger::Talk, 1009114, { dialogue( 19 ) } ).count( Counter::AL, 2, 2 ).withoutProgress();
    step( 4, Trigger::UseItem, 1009114, { dialogue( 20 ) } ).count( Counter::AL, 2, 2 ).ambush( 2, { 4868007 } );
    step( 5, Trigger::Talk, 1009105, { dialogue( 23 ) } );
    step( 6, Trigger::Talk, 1009414, { dialogue( 25 ) } );
    step( 7, Trigger::Talk, 1009115, { dialogue( 28 ) } ).count( Counter::AL, 2, 1 ).withoutProgress();
    step( 7, Trigger::UseItem, 1009115, { dialogue( 29 ) } ).count( Counter::AL, 2, 1 ).ambush( 1, { 4868012 } );
    step( 7, Trigger::Talk, 1009414, { dialogue( 32 ) } ).count( Counter::AL, 2, 2 ).withoutProgress();
    step( 7, Trigger::UseItem, 1009414, { dialogue( 33 ) } ).count( Counter::AL, 2, 2 );
    step( SeqFinish, Trigger::Talk, 1009414, { rewards( 36 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse309 );
