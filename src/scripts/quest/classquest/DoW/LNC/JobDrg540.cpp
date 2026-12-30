#include "quest/QuestRoute.h"

using namespace Sapphire;

// Sworn Upon a Lance
class JobDrg540 : public ScriptAPI::QuestRoute
{
public:
  JobDrg540() : QuestRoute( 67228 )
  {
    step( 0, Trigger::Talk, 1006748, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013450, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1013456, { prompt( 10 ) } ).challenge( 116 );
    step( 3, Trigger::Talk, 1013457, { dialogue( 18 ) } );
    step( 4, Trigger::Talk, 1013464, { dialogue( 32 ) } );
    step( SeqFinish, Trigger::Talk, 1006748, { rewards( 43 ) } );
  }
};

EXPOSE_SCRIPT( JobDrg540 );
