#include "quest/QuestRoute.h"

using namespace Sapphire;

// By the Lights of Ishgard
class GaiUsc002 : public ScriptAPI::QuestRoute
{
public:
  GaiUsc002() : QuestRoute( 66475 )
  {
    step( 0, Trigger::Talk, 1006467, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002170, { dialogue( 4 ) } ).interact( 1 ).ambush( 1, { 4297103, 4297104, 4297106 } ).guardedBy( 4297079 );
    step( 2, Trigger::Talk, 2002590, { dialogue( 5 ) } ).interact( 1 ).give( Counter::BH, 1 );
    step( SeqFinish, Trigger::Talk, 1006467, { prompt( 10 ), rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( GaiUsc002 );
