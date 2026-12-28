#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Final Ignominy
class GaiUsb313 : public ScriptAPI::QuestRoute
{
public:
  GaiUsb313() : QuestRoute( 66390 )
  {
    step( 0, Trigger::Talk, 1006266, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006272, { dialogue( 2 ) } )
      .give( Counter::BH, 3 ).give( Counter::BL, 3 ).give( Counter::CH, 2 );
    step( 2, Trigger::Talk, 2002676, { prompt( 3 ), dialogue( 4 ) } ).interact( 1 ).give( Counter::BH, 3 ).give( Counter::BL, 2 );
    step( 3, Trigger::Talk, 2002675, { prompt( 5 ), dialogue( 6 ) } ).interact( 1 ).give( Counter::BH, 3 );
    step( 4, Trigger::Talk, 2002067, { dialogue( 13 ) } ).withoutProgress();
    step( 4, Trigger::UseItem, 2002067, { dialogue( 14 ) } ).count( Counter::AL, 3, 1 ).spend( Counter::BH );
    step( 4, Trigger::Talk, 2002068, { dialogue( 15 ) } ).withoutProgress();
    step( 4, Trigger::UseItem, 2002068, { dialogue( 16 ) } ).count( Counter::AL, 3, 2 ).spend( Counter::BH );
    step( 4, Trigger::Talk, 2002069, { dialogue( 17 ) } ).withoutProgress();
    step( 4, Trigger::UseItem, 2002069, { dialogue( 18 ) } ).count( Counter::AL, 3, 3 ).spend( Counter::BH );
    step( SeqFinish, Trigger::Talk, 1006266, { rewards( 29 ) } );
  }
};

EXPOSE_SCRIPT( GaiUsb313 );
