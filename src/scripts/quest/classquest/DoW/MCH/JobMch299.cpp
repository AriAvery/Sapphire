#include "quest/QuestRoute.h"

using namespace Sapphire;

// So You Want to Be a Machinist
class JobMch299 : public ScriptAPI::QuestRoute
{
public:
  JobMch299() : QuestRoute( 67645 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ) } );
  }
};

EXPOSE_SCRIPT( JobMch299 );
