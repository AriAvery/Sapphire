#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Hands of Fate
class JobAst600 : public ScriptAPI::QuestRoute
{
public:
  JobAst600() : QuestRoute( 67561 )
  {
    step( 0, Trigger::Talk, 1012222, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1015108, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1015111, { dialogue( 5 ) } );
    step( 3, Trigger::Talk, 1015114, { prompt( 11 ) } ).challenge( 141 );
    step( 4, Trigger::Talk, 1015114, { dialogue( 17 ) } );
    step( SeqFinish, Trigger::Talk, 1012222, { rewards( 21 ) } );
  }
};

EXPOSE_SCRIPT( JobAst600 );
