#include "quest/QuestRoute.h"

using namespace Sapphire;

// Chimerical Maintenance
class HeaVna704 : public ScriptAPI::QuestRoute
{
public:
  HeaVna704() : QuestRoute( 67202 )
  {
    step( 0, Trigger::Talk, 1012802, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1012807, { dialogue( 5 ) } );
    step( 2, Trigger::Talk, 2005567 ).interact( 50 ).count( Counter::AL, 3, 1 )
      .ambush( 1, { 5868108, 5868109 } );
    step( 2, Trigger::Talk, 2005568 ).interact( 50 ).count( Counter::AL, 3, 2 )
      .ambush( 3, { 5868110, 5868111 } );
    step( 2, Trigger::Talk, 2005569 ).interact( 50 ).count( Counter::AL, 3, 3 )
      .ambush( 5, { 5868112, 5868113, 5868114 } );
    step( 3, Trigger::Talk, 1012807, { dialogue( 37 ), dialogue( 38, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 2006364, { dialogue( 42, HIDE_HOTBAR | CONDITION_CUTSCENE ), rewards( 43 ) } ).travel( 402, 5918521 );
  }
};

EXPOSE_SCRIPT( HeaVna704 );
