#include "quest/QuestRoute.h"

using namespace Sapphire;

// Against the Shadow
class JobMnk540 : public ScriptAPI::QuestRoute
{
public:
  JobMnk540() : QuestRoute( 67564 )
  {
    step( 0, Trigger::Talk, 1013971, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013997, { prompt( 2 ) } ).challenge( 123 );
    step( 2, Trigger::Talk, 1013997 );
    step( SeqFinish, Trigger::Talk, 1013971, { rewards( 6 ) } );
  }
};

EXPOSE_SCRIPT( JobMnk540 );
