#include "quest/QuestRoute.h"

using namespace Sapphire;

// Fortune Favors the Bole
class JobAst301 : public ScriptAPI::QuestRoute
{
public:
  JobAst301() : QuestRoute( 67549 )
  {
    step( 0, Trigger::Talk, 1014981, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014981, { prompt( 5 ) } ).challenge( 143 );
    step( SeqFinish, Trigger::Talk, 1012222, { rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( JobAst301 );
