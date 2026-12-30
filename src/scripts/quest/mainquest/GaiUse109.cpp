#include "quest/QuestRoute.h"

using namespace Sapphire;

// Crate Go Kaboom
class GaiUse109 : public ScriptAPI::QuestRoute
{
public:
  GaiUse109() : QuestRoute( 66719 )
  {
    step( 0, Trigger::Talk, 1006552, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002847, { dialogue( 2 ) } ).count( Counter::AL, 3, 1 ).withoutProgress();
    step( 1, Trigger::UseItem, 2002847, { dialogue( 3 ) } ).count( Counter::AL, 3, 1 );
    step( 1, Trigger::Talk, 2002848, { dialogue( 4 ) } ).count( Counter::AL, 3, 2 ).withoutProgress();
    step( 1, Trigger::UseItem, 2002848, { dialogue( 5 ) } ).count( Counter::AL, 3, 2 );
    step( 1, Trigger::Talk, 2002849, { dialogue( 6 ) } ).count( Counter::AL, 3, 3 ).withoutProgress();
    step( 1, Trigger::UseItem, 2002849, { dialogue( 7 ) } ).count( Counter::AL, 3, 3 );
    step( SeqFinish, Trigger::Talk, 1006552, { rewards( 9 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse109 );
