#include "quest/QuestRoute.h"

using namespace Sapphire;

// Ishgardian Justice
class JobDrk301 : public ScriptAPI::QuestRoute
{
public:
  JobDrk301() : QuestRoute( 67590 )
  {
    step( 0, Trigger::Talk, 1014875, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014879, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014880, { dialogue( 3 ) } );
    step( 3, Trigger::Talk, 1014882, { dialogue( 8 ) } );
    step( 4, Trigger::Talk, 1014883, { prompt( 11 ) } ).challenge( 145 );
    step( 5, Trigger::Talk, 1014888, { dialogue( 16 ) } );
    step( SeqFinish, Trigger::Talk, 1014889, { rewards( 21 ) } );
  }
};

EXPOSE_SCRIPT( JobDrk301 );
