#include "IxalQuest.h"

using namespace Sapphire;

// Lathe to the Party
class BanIxa005 : public ScriptAPI::IxalQuest
{
public:
  BanIxa005() : IxalQuest( 67026 )
  {
    step( 0, Trigger::Talk, 1009199, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1009204, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1009610, { dialogue( 4 ) } );
    step( 3, Trigger::Talk, 1002804, { dialogue( 7 ) } );
    step( 4, Trigger::Talk, 2004543, { dialogue( 14 ) } ).interact( 32 ).give( Counter::BH, 1 );
    step( SeqFinish, Trigger::Talk, 1009199, { prompt( 23 ), rewards( 24 ) } ).restoreView();
  }
};

EXPOSE_SCRIPT( BanIxa005 );
