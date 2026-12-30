#include "quest/QuestRoute.h"

using namespace Sapphire;

// Better Axe Around
class JobWar501 : public ScriptAPI::QuestRoute
{
public:
  JobWar501() : QuestRoute( 66121 )
  {
    step( 0, Trigger::Talk, 1006746, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013279, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1007067 ).count( Counter::AL, 3, 1 );
    step( 2, Trigger::Talk, 1004349 ).count( Counter::AL, 3, 2 );
    step( 2, Trigger::Talk, 1006550 ).count( Counter::AL, 3, 3 );
    step( 3, Trigger::Talk, 2005571 ).interact( 1 );
    step( SeqFinish, Trigger::Talk, 1013279, { rewards( 29 ) } );
  }
};

EXPOSE_SCRIPT( JobWar501 );
