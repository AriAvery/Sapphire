#include "quest/QuestRoute.h"

using namespace Sapphire;

// Morbid Motivation
class JobRel006 : public ScriptAPI::QuestRoute
{
public:
  JobRel006() : QuestRoute( 66677 )
  {
    step( 0, Trigger::Talk, 1006981, { prompt( 0 ), dialogue( 1 ) } );
    awaitDuty( 1 );
    step( SeqFinish, Trigger::Talk, 1006981, { prompt( 3 ), rewards( 4 ) } );
  }
};

EXPOSE_SCRIPT( JobRel006 );
