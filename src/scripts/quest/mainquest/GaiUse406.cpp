#include "quest/QuestRoute.h"

using namespace Sapphire;

// Dark Words, Dark Deeds
class GaiUse406 : public ScriptAPI::QuestRoute
{
public:
  GaiUse406() : QuestRoute( 65605 )
  {
    step( 0, Trigger::Talk, 1006444, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2004652, { dialogue( 3, HIDE_HOTBAR | CONDITION_CUTSCENE ), dialogue( 4 ) } ).interact( 12 );
    step( 2, Trigger::Talk, 2004653, { dialogue( 12 ) } ).interact( 12 );
    step( 3, Trigger::Talk, 2004654, { dialogue( 17 ) } ).interact( 12 );
    step( 4, Trigger::Talk, 2004655, { dialogue( 22, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).interact( 12 );
    step( SeqFinish, Trigger::Talk, 1006444, { rewards( 25 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse406 );
