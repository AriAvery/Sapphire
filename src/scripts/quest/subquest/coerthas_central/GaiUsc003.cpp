#include "quest/QuestRoute.h"

using namespace Sapphire;

// Blood for Blood
class GaiUsc003 : public ScriptAPI::QuestRoute
{
public:
  GaiUsc003() : QuestRoute( 66476 )
  {
    step( 0, Trigger::Talk, 1006467, { prompt( 0 ), dialogue( 1 ) } ).give( Counter::BH, 1 );
    step( 1, Trigger::Talk, 1006466, { prompt( 2 ), dialogue( 3 ) } );
    step( 2, Trigger::Talk, 1006468, { prompt( 4 ), dialogue( 5 ) } );
    step( 3, Trigger::Talk, 1006468, { dialogue( 6 ) } ).withoutProgress();
    step( 3, Trigger::Emote, 1006468, { dialogue( 7 ) } ).when( 12 );
    step( 4, Trigger::Talk, 2002174, { dialogue( 9 ) } ).interact( 1 );
    step( 4, Trigger::Talk, 1006468, { dialogue( 11 ) } ).withoutProgress();
    step( 5, Trigger::Talk, 2002175, { dialogue( 12 ) } ).interact( 1 ).give( Counter::BL, 1 );
    step( SeqFinish, Trigger::Talk, 1006444, { prompt( 16 ), rewards( 17 ) } );
  }
};

EXPOSE_SCRIPT( GaiUsc003 );
