#include "quest/QuestRoute.h"

using namespace Sapphire;

// Matoya's Cave
class HeaVna610 : public ScriptAPI::QuestRoute
{
public:
  HeaVna610() : QuestRoute( 67195 )
  {
    step( 0, Trigger::Talk, 1012421, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1012423, { dialogue( 3 ) } );
    step( 2, Trigger::Talk, 2005532 ).interact( 32 )
      .ambush( 1, { 5860146, 5860149, 5860150 } ).countDefeats( Counter::AL, 0 );
    step( SeqFinish, Trigger::Talk, 1012423, { dialogue( 15 ), rewards( 16, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).travel( 463, 5860263 );
  }
};

EXPOSE_SCRIPT( HeaVna610 );
