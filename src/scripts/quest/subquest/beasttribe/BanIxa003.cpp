#include "IxalQuest.h"

using namespace Sapphire;

// A Designer Job
class BanIxa003 : public ScriptAPI::IxalQuest
{
public:
  BanIxa003() : IxalQuest( 67024 )
  {
    step( 0, Trigger::Talk, 1009199, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1009600, { dialogue( 3 ) } ).interact( 35 );
    step( 2, Trigger::Talk, 1009600, { dialogue( 5 ) } ).give( Counter::BH, 1 );
    step( 3, Trigger::Talk, 1009217, { prompt( 7 ), dialogue( 8 ) } );
    delivery( SeqFinish, 1009199, { prompt( 11 ), rewards( 12 ) }, 8130 ).restoreView();
  }
};

EXPOSE_SCRIPT( BanIxa003 );
