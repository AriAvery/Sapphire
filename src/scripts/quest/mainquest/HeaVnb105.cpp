#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Little Slow, a Little Late
class HeaVnb105 : public ScriptAPI::QuestRoute
{
public:
  HeaVnb105() : QuestRoute( 67696 )
  {
    step( 0, Trigger::Talk, 1015998, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1011928, { dialogue( 4 ) } );
    step( 2, Trigger::Range, 6082117 ).ambush( 1, { 6082114, 6082115 } ).countDefeats( Counter::AL, 0 );
    step( 3, Trigger::Talk, 2006607, { dialogue( 11, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).interact( 11 ).travel( 398, 6082257 );
    step( SeqFinish, Trigger::Talk, 1016002, { dialogue( 13, HIDE_HOTBAR | CONDITION_CUTSCENE ), rewards( 14 ) } );
  }
};

EXPOSE_SCRIPT( HeaVnb105 );
