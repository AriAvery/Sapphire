#include "TimelineQuestBattle.h"

using namespace Sapphire;

class TheFlameintheAbyss : public ScriptAPI::TimelineQuestBattle
{
public:
  TheFlameintheAbyss() :
    TimelineQuestBattle( 147, "TheFlameintheAbyss", { -157.327f, -23.2941f, 282.125f }, 5, 6 )
  {
  }
};

EXPOSE_SCRIPT( TheFlameintheAbyss );
