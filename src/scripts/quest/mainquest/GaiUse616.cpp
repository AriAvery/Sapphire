#include "quest/QuestRoute.h"

using namespace Sapphire;

// Before the Dawn
class GaiUse616 : public ScriptAPI::QuestRoute
{
public:
  GaiUse616() : QuestRoute( 65964 )
  {
    step( 0, Trigger::Talk, 1006384, { prompt( 0 ), dialogue( 1, HIDE_HOTBAR | CONDITION_CUTSCENE ), dialogue( 2 ) } );
    step( SeqFinish, Trigger::Talk, 1007603, { rewards( 4 ), dialogue( 5, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).travel( 395, 5649565 );
  }
};

EXPOSE_SCRIPT( GaiUse616 );
