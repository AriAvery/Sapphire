#include "quest/QuestRoute.h"

using namespace Sapphire;

// All by Ourselves
class GaiUsb903 : public ScriptAPI::QuestRoute
{
public:
  GaiUsb903() : QuestRoute( 66462 )
  {
    step( 0, Trigger::Talk, 1006447, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002157, { dialogue( 4 ) } ).interact( 1 ).ambush( 1, { 4293210, 4293211 } ).guardedBy( 4293212 ).give( Counter::BH, 1 );
    step( 2, Trigger::Talk, 1006444, { dialogue( 8 ) } );
    step( SeqFinish, Trigger::Talk, 1006447, { rewards( 9 ) } );
  }
};

EXPOSE_SCRIPT( GaiUsb903 );
