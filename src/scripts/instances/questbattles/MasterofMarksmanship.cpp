#include "TimelineQuestBattle.h"

using namespace Sapphire;

class MasterofMarksmanship : public ScriptAPI::TimelineQuestBattle
{
public:
  MasterofMarksmanship() :
    TimelineQuestBattle( 127, "MasterofMarksmanship", { -230.291f, 63.8896f, -257.461f }, 1, 255 )
  {
  }
};

EXPOSE_SCRIPT( MasterofMarksmanship );
