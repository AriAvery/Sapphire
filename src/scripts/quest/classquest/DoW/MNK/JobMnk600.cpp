#include "quest/QuestRoute.h"

using namespace Sapphire;

// Appetite for Destruction
class JobMnk600 : public ScriptAPI::QuestRoute
{
public:
  JobMnk600() : QuestRoute( 67567 )
  {
    step( 0, Trigger::Talk, 1013971, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014012, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014011, { prompt( 4 ) } ).challenge( 132 );
    step( SeqFinish, Trigger::Talk, 1014112, { rewards( 7 ) } );
  }
};

EXPOSE_SCRIPT( JobMnk600 );
