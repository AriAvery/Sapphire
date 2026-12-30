#include "quest/QuestRoute.h"

using namespace Sapphire;

// Lurkers in the Grotto
class ManSea005 : public ScriptAPI::QuestRoute
{
public:
  ManSea005() : QuestRoute( 66079 )
  {
    constexpr auto cutscene = FADE_OUT | CONDITION_CUTSCENE | HIDE_UI;
    step( 0, Trigger::Talk, 1002626, { prompt( 0 ), dialogue( 1, cutscene ) } );
    step( 1, Trigger::Talk, 2001582, { dialogue( 2 ), prompt( 3 ) } ).interact( 16 ).challenge( 35 );
    // Only the duty completion script advances to sequence 2. Play the
    // aftermath on returning to Middle La Noscea, including after a relog.
    step( 2, Trigger::Territory, 134, { dialogue( 4, cutscene ) } ).give( Counter::BH, 1 ).restoreView();
    step( SeqFinish, Trigger::Talk, 1002626, { prompt( 5, NONE ), rewards( 6, cutscene ) } );
  }
};

EXPOSE_SCRIPT( ManSea005 );
