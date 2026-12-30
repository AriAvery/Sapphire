#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Miner Negotiation
class JobSmn540 : public ScriptAPI::QuestRoute
{
public:
  JobSmn540() : QuestRoute( 67638 )
  {
    step( 0, Trigger::Talk, 1014028, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014029, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 2005969 ).interact( 1 ).count( Counter::AL, 3, 1 ).ambush( 1, { 5900245 } );
    step( 2, Trigger::Talk, 2005970 ).interact( 1 ).count( Counter::AL, 3, 2 ).ambush( 2, { 5900251 } );
    step( 2, Trigger::Talk, 2005971 ).interact( 1 ).count( Counter::AL, 3, 3 )
      .ambush( 3, { 5900258, 5900301, 5900303 } );
    step( 3, Trigger::Talk, 1014029, { dialogue( 25 ) } );
    step( SeqFinish, Trigger::Talk, 1014028, { rewards( 28 ) } );
  }
};

EXPOSE_SCRIPT( JobSmn540 );
