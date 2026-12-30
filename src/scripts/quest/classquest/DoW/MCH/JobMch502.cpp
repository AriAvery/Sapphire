#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Joye-less Celebration
class JobMch502 : public ScriptAPI::QuestRoute
{
public:
  JobMch502() : QuestRoute( 67241 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014793, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014795 );
    step( SeqFinish, Trigger::Talk, 1014796, { rewards( 7 ) } );
  }
};

EXPOSE_SCRIPT( JobMch502 );
