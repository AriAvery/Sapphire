#include "quest/QuestRoute.h"

using namespace Sapphire;

// Ewer Right
class JobAst450 : public ScriptAPI::QuestRoute
{
public:
  JobAst450() : QuestRoute( 67553 )
  {
    step( 0, Trigger::Talk, 1012222, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006377, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1012222, { dialogue( 3 ) } );
    step( 3, Trigger::Talk, 1014949, { prompt( 7 ) } ).challenge( 120 );
    step( 4, Trigger::Talk, 2006318, { dialogue( 13 ) } ).interact( 1 );
    step( SeqFinish, Trigger::Talk, 1012222, { rewards( 21 ) } );
  }
};

EXPOSE_SCRIPT( JobAst450 );
