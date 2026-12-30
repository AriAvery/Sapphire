#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Dark Spectacle
class JobDrk299 : public ScriptAPI::QuestRoute
{
public:
  JobDrk299() : QuestRoute( 67646 )
  {
    step( 0, Trigger::Talk, 1014873, { prompt( 0 ) } );
  }
};

EXPOSE_SCRIPT( JobDrk299 );
