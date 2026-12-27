#include "quest/QuestRoute.h"

using namespace Sapphire;

// His Dark Materia
class JobRel015 : public ScriptAPI::QuestRoute
{
public:
  JobRel015() : QuestRoute( 65897 )
  {
    step( 0, Trigger::Talk, 1003075, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 1, Trigger::Talk, 1001425, { dialogue( 2 ) } );
    step( SeqFinish, Trigger::Talk, 1003075, { rewards( 5 ) } );
  }
};

EXPOSE_SCRIPT( JobRel015 );
