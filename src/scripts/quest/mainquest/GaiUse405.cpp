#include "quest/QuestRoute.h"

using namespace Sapphire;

// Strength in Unity
class GaiUse405 : public ScriptAPI::QuestRoute
{
public:
  GaiUse405() : QuestRoute( 65598 )
  {
    step( 0, Trigger::Talk, 1009977, { prompt( 0 ), dialogue( 1 ) } );
    step( SeqFinish, Trigger::Talk, 1006444, { dialogue( 2, HIDE_HOTBAR | CONDITION_CUTSCENE ), dialogue( 3, HIDE_HOTBAR | CONDITION_CUTSCENE ), rewards( 4 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse405 );
