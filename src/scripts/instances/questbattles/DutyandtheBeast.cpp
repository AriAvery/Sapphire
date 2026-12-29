#include "TimelineQuestBattle.h"

using namespace Sapphire;

class DutyandtheBeast : public ScriptAPI::TimelineQuestBattle
{
public:
  DutyandtheBeast() :
    TimelineQuestBattle( 102, "DutyandtheBeast", { 545.0f, 348.0f, -750.0f }, 1, 255 )
  {
  }
};

EXPOSE_SCRIPT( DutyandtheBeast );
