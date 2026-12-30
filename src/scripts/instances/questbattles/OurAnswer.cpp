#include "TimelineQuestBattle.h"

using namespace Sapphire;

class OurAnswer : public ScriptAPI::TimelineQuestBattle
{
public:
  OurAnswer() :
    TimelineQuestBattle( 146, "OurAnswer", { -464.709f, 210.986f, -222.583f }, 5, 255 )
  {
  }
};

EXPOSE_SCRIPT( OurAnswer );
