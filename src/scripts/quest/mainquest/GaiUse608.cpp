#include "quest/QuestRoute.h"

using namespace Sapphire;

// Administrative Decision
class GaiUse608 : public ScriptAPI::QuestRoute
{
public:
  GaiUse608() : QuestRoute( 65956 )
  {
    step( 0, Trigger::Talk, 1010897, { prompt( 0 ), dialogue( 1 ) } ).restoreView();
    step( 1, Trigger::Talk, 2005060, { dialogue( 3 ) } ).interact( 41 );
    step( 2, Trigger::Talk, 1011612, { dialogue( 5 ) } );
    step( 3, Trigger::Talk, 1010979, { dialogue( 6 ) } );
    step( SeqFinish, Trigger::Talk, 1008969, { rewards( 7 ) } ).restoreView();
  }
};

EXPOSE_SCRIPT( GaiUse608 );
