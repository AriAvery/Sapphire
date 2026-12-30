#include "quest/QuestRoute.h"

using namespace Sapphire;

// Master of Marksmanship
class JobMch301 : public ScriptAPI::QuestRoute
{
public:
  JobMch301() : QuestRoute( 67233 )
  {
    step( 0, Trigger::Talk, 1014739, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014742, { prompt( 5 ) } ).challenge( 127 );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( JobMch301 );
