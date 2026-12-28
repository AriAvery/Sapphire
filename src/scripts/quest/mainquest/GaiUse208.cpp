#include "quest/QuestRoute.h"

using namespace Sapphire;

// Why We Adventure
class GaiUse208 : public ScriptAPI::QuestRoute
{
public:
  GaiUse208() : QuestRoute( 66888 )
  {
    step( 0, Trigger::Talk, 1008639, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1008632, { dialogue( 3 ) } );
    step( 2, Trigger::Talk, 2003573 ).interact( 50 ).ambush( 1, { 4622373 } );
    step( 3, Trigger::Talk, 1008640, { dialogue( 18, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1008623, { rewards( 26 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse208 );
