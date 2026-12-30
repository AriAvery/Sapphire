#include "TimelineQuestBattle.h"

using namespace Sapphire;

class AgainsttheShadow : public ScriptAPI::TimelineQuestBattle
{
public:
  AgainsttheShadow() :
    TimelineQuestBattle( 123, "AgainsttheShadow", { -76.2324f, 68.1411f, -169.131f }, 1, 2 )
  {
  }
};

EXPOSE_SCRIPT( AgainsttheShadow );
