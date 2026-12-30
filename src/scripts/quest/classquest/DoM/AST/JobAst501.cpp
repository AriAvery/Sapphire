#include "quest/QuestRoute.h"

using namespace Sapphire;

// Spearheading Initiatives
class JobAst501 : public ScriptAPI::QuestRoute
{
public:
  JobAst501() : QuestRoute( 67555 )
  {
    step( 0, Trigger::Talk, 1014944, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1012222, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014957, { prompt( 4 ) } ).challenge( 119 );
    step( 3, Trigger::Talk, 1014960, { dialogue( 10 ) } );
    step( 4, Trigger::Talk, 1014961, { dialogue( 14 ) } );
    step( SeqFinish, Trigger::Talk, 2006367, { rewards( 25 ) } );
  }
};

EXPOSE_SCRIPT( JobAst501 );
