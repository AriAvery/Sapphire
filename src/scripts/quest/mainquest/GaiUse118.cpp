#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Gifted
class GaiUse118 : public ScriptAPI::QuestRoute
{
public:
  GaiUse118() : QuestRoute( 66728 )
  {
    step( 0, Trigger::Talk, 1006693, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1007478, { dialogue( 2 ), dialogue( 3, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( 2, Trigger::Range, 4502916, { dialogue( 4, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 3, Trigger::Range, 4502918 ).ambush( 1, { 4502922, 4502923, 4502924 } );
    step( 4, Trigger::Range, 4502919 ).ambush( 1, { 4502925 } );
    step( 5, Trigger::Range, 4502920 ).ambush( 1, { 4502927, 4502928 } );
    step( 6, Trigger::Range, 4502921 ).ambush( 1, { 4502929, 4502930, 4502931, 4502932 } );
    step( 7, Trigger::Talk, 1007751, { dialogue( 30, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 1006693, { rewards( 34 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse118 );
