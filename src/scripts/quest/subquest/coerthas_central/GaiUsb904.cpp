#include "quest/QuestRoute.h"

using namespace Sapphire;

// Factual Folklore
class GaiUsb904 : public ScriptAPI::QuestRoute
{
public:
  GaiUsb904() : QuestRoute( 66463 )
  {
    step( 0, Trigger::Talk, 1006448, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002158, { dialogue( 3 ) } ).interact( 1 ).ambush( 1, { 4293214 } ).give( Counter::BH, 1 );
    step( 2, Trigger::Talk, 1006448, { prompt( 4 ), dialogue( 5 ) } ).give( Counter::CH, 3 );
    step( 3, Trigger::Talk, 1006449, { prompt( 6 ), dialogue( 7 ) } ).count( Counter::AH, 3, 1 ).mark( Counter::AL ).spend( Counter::CH );
    step( 3, Trigger::Talk, 1006450, { prompt( 8 ), dialogue( 9 ) } ).count( Counter::AH, 3, 2 ).mark( Counter::BH ).spend( Counter::CH );
    step( 3, Trigger::Talk, 1006451, { prompt( 10 ), dialogue( 11 ) } ).count( Counter::AH, 3, 3 ).mark( Counter::BL ).spend( Counter::CH );
    step( 4, Trigger::Talk, 1006448, { dialogue( 12 ) } ).give( Counter::BH, 1 );
    step( SeqFinish, Trigger::Talk, 1007567, { prompt( 13 ), rewards( 14 ) } );
  }
};

EXPOSE_SCRIPT( GaiUsb904 );
