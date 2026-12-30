#include "quest/QuestRoute.h"

using namespace Sapphire;

// Hanging in the Balance
class JobAst350 : public ScriptAPI::QuestRoute
{
public:
  JobAst350() : QuestRoute( 67550 )
  {
    step( 0, Trigger::Talk, 1012222, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014935, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 2006314 );
    step( 3, Trigger::Talk, 1014941 );
    step( 4, Trigger::Talk, 2006315 );
    step( 5, Trigger::Talk, 1014941 );
    step( SeqFinish, Trigger::Talk, 1012222, { rewards( 35 ) } );
  }
};

EXPOSE_SCRIPT( JobAst350 );
