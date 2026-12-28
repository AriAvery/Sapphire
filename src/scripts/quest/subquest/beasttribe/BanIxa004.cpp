#include "IxalQuest.h"

using namespace Sapphire;

// The Boy from Gridania
class BanIxa004 : public ScriptAPI::IxalQuest
{
public:
  BanIxa004() : IxalQuest( 67025 )
  {
    step( 0, Trigger::Talk, 1009204, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1000107, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1000195, { dialogue( 4 ) } ).give( Counter::BH, 1 );
    step( 3, Trigger::Talk, 1009607, { prompt( 7 ), dialogue( 8 ) } ).give( Counter::BH, 1 );
    step( 4, Trigger::Talk, 1009218, { prompt( 12 ), dialogue( 13 ) } );
    delivery( SeqFinish, 1009204, { prompt( 18 ), rewards( 19 ) }, 8131 ).restoreView();
  }
};

EXPOSE_SCRIPT( BanIxa004 );
