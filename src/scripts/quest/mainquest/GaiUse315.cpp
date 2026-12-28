#include "quest/QuestRoute.h"

using namespace Sapphire;

// Guardian of Eorzea
class GaiUse315 : public ScriptAPI::QuestRoute
{
public:
  GaiUse315() : QuestRoute( 66992 )
  {
    step( 0, Trigger::Talk, 1009058, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1008980, { dialogue( 2 ) } ).restoreView();
    step( 2, Trigger::Talk, 1009282, { prompt( 4 ) } ).challenge( 89 );
    step( SeqFinish, Trigger::Talk, 1009021, { rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse315 );
