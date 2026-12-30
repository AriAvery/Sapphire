#include "quest/QuestRoute.h"

using namespace Sapphire;

// An Exemplary Example
class JobPld501 : public ScriptAPI::QuestRoute
{
public:
  JobPld501() : QuestRoute( 67568 )
  {
    step( 0, Trigger::Talk, 1006747, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014046, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014121 );
    step( 3, Trigger::Talk, 2005978 ).interact( 1 )
      .ambush( 1, { 5899999 } );
    step( 4, Trigger::Talk, 1014121 );
    step( 5, Trigger::Talk, 1006747 );
    step( SeqFinish, Trigger::Talk, 1003995, { rewards( 41 ) } );
  }
};

EXPOSE_SCRIPT( JobPld501 );
