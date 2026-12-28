#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Final Flight of the Enterprise
class GaiUsb808 : public ScriptAPI::QuestRoute
{
public:
  GaiUsb808() : QuestRoute( 66453 )
  {
    step( 0, Trigger::Talk, 1006384, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006434, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 2002320, { dialogue( 3 ) } ).interact( 32 ).give( Counter::BH, 1 );
    step( 2, Trigger::Talk, 1006434, { dialogue( 5 ) } ).withoutProgress();
    step( 3, Trigger::Talk, 1006434, { prompt( 6 ), dialogue( 7 ) } );
    step( 4, Trigger::Talk, 1006384, { dialogue( 8 ) } ).give( Counter::BH, 1 );
    step( 5, Trigger::Talk, 1006383, { dialogue( 9 ) } ).give( Counter::BH, 1 ).give( Counter::BL, 1 );
    step( SeqFinish, Trigger::Talk, 1006435, { prompt( 10 ), rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( GaiUsb808 );
