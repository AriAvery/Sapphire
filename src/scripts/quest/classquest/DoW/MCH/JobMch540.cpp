#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Joye-ful Reunion
class JobMch540 : public ScriptAPI::QuestRoute
{
public:
  JobMch540() : QuestRoute( 67243 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014805, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014809, { dialogue( 7 ) } );
    step( 3, Trigger::Hit, 1014810 ).when( 2872 );
    step( 4, Trigger::Talk, 1014811, { prompt( 14 ) } ).challenge( 118 );
    step( 5, Trigger::Talk, 1014816, { dialogue( 19 ) } );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 26 ) } );
  }
};

EXPOSE_SCRIPT( JobMch540 );
