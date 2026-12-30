#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Green Death
class JobSch501 : public ScriptAPI::QuestRoute
{
public:
  JobSch501() : QuestRoute( 67207 )
  {
    step( 0, Trigger::Talk, 1006757, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013135 );
    step( 2, Trigger::Talk, 2005518 ).interact( 1 )
      .ambush( 1, { 5860068 } );
    step( 3, Trigger::Talk, 2005519 ).interact( 1 );
    step( SeqFinish, Trigger::Talk, 1013135, { rewards( 14 ) } );
  }
};

EXPOSE_SCRIPT( JobSch501 );
