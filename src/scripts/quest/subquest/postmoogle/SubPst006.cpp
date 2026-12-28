#include "quest/QuestRoute.h"

using namespace Sapphire;

// Dubious Dancing
class SubPst006 : public ScriptAPI::QuestRoute
{
public:
  SubPst006() : QuestRoute( 67068 )
  {
    step( 0, Trigger::Talk, 1009153, { prompt( 0 ), dialogue( 1 ) } ).give( Counter::BH, 1 );
    step( 1, Trigger::Talk, 1006273, { prompt( 2 ), dialogue( 3 ) } ).give( Counter::BH, 1 );
    step( 2, Trigger::Talk, 1009267, { prompt( 5 ), dialogue( 6 ) } ).give( Counter::BH, 3 );
    step( 3, Trigger::Talk, 1009268, { dialogue( 8 ) } ).give( Counter::BH, 3 );
    step( 4, Trigger::Talk, 1009268, { dialogue( 10, NONE ) } ).withoutProgress();
    step( 4, Trigger::UseItem, 1009268, { dialogue( 11 ) } ).interact( 1 ).give( Counter::BH, 2 );
    step( 5, Trigger::Talk, 1009268, { dialogue( 14, NONE ) } ).withoutProgress();
    step( 5, Trigger::UseItem, 1009268, { dialogue( 15 ) } ).interact( 1 ).give( Counter::BH, 1 );
    step( 6, Trigger::Talk, 1009268, { dialogue( 18, NONE ) } ).withoutProgress();
    step( 6, Trigger::UseItem, 1009268, { dialogue( 19 ) } ).interact( 1 );
    step( 7, Trigger::Talk, 1006273, { dialogue( 22 ) } );
    step( 8, Trigger::Talk, 2004284, { dialogue( 24, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).interact( 10 );
    step( SeqFinish, Trigger::Talk, 1006273, { rewards( 29 ) } );
  }
};

EXPOSE_SCRIPT( SubPst006 );
