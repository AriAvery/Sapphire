#include "TimelineQuestBattle.h"

using namespace Sapphire;

class AndMyAxe : public ScriptAPI::TimelineQuestBattle
{
public:
  AndMyAxe() :
    TimelineQuestBattle( 103, "AndMyAxe", { -110.542f, -26.1698f, 36.5425f }, 4, 255 )
  {
  }
};

EXPOSE_SCRIPT( AndMyAxe );
