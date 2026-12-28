#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Royal Reception
class ManWil009 : public ScriptAPI::QuestRoute
{
public:
  ManWil009() : QuestRoute( 66088 )
  {
    step( 0, Trigger::Talk, 1001353, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1001821, { dialogue( 2 ), dialogue( 3 ), dialogue( 4, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } )
      .wear( 4196, 5 ).restoreView();
    step( SeqFinish, Trigger::Talk, 1004004, { rewards( 8 ) } );
  }
};

EXPOSE_SCRIPT( ManWil009 );
