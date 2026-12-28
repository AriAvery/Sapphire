#include "quest/QuestRoute.h"

using namespace Sapphire;

// Three for Three
class GaiUsb607 : public ScriptAPI::QuestRoute
{
public:
  GaiUsb607() : QuestRoute( 66425 )
  {
    step( 0, Trigger::Talk, 1006380, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002261, { dialogue( 4 ) } ).interact( 1 ).count( Counter::BL, 1, 1 ).ambush( 1, { 4290078, 4290079, 4290080 } ).guardedBy( 4290068 ).mark( Counter::CH ).give( Counter::BH, 1 ).give( Counter::BL, 1 ).give( Counter::CH, 1 );
    step( 1, Trigger::Talk, 2002111, { dialogue( 5 ) } ).interact( 1 ).count( Counter::AH, 2, 2 ).mark( Counter::CL ).give( Counter::BH, 1 ).give( Counter::BL, 1 ).give( Counter::CH, 1 );
    step( 1, Trigger::Talk, 2002110, { dialogue( 7 ) } ).interact( 1 ).count( Counter::AH, 2, 3 ).mark( Counter::DH ).give( Counter::BH, 1 ).give( Counter::BL, 1 ).give( Counter::CH, 1 );
    step( SeqFinish, Trigger::Talk, 1006380, { prompt( 9 ), rewards( 10, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( GaiUsb607 );
