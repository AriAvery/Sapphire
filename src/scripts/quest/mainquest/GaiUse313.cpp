#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Hard Hapalit to Break
class GaiUse313 : public ScriptAPI::QuestRoute
{
public:
  GaiUse313() : QuestRoute( 66990 )
  {
    step( 0, Trigger::Talk, 1008969, { prompt( 0 ), dialogue( 1 ) } ).restoreView();
    step( 1, Trigger::Talk, 1006530, { dialogue( 2 ) } );
    step( 2, Trigger::Range, 4867451 ).ambush( 1, { 4867448 } );
    step( 3, Trigger::Talk, 1009076, { dialogue( 6 ) } );
    step( 4, Trigger::Emote, 1009076, { dialogue( 12 ) } ).when( 17 );
    step( SeqFinish, Trigger::Talk, 1006530, { rewards( 15 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse313 );
