#include "TimelineQuestBattle.h"

using namespace Sapphire;

class BloodontheSands : public ScriptAPI::TimelineQuestBattle
{
public:
  BloodontheSands() :
    TimelineQuestBattle( 117, "BloodontheSands", { 433.118f, 14.7162f, 708.217f }, 4, 255 )
  {
  }
};

EXPOSE_SCRIPT( BloodontheSands );
