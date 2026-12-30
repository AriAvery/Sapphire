#include "TimelineQuestBattle.h"

using namespace Sapphire;

class SwornUponaLance : public ScriptAPI::TimelineQuestBattle
{
public:
  SwornUponaLance() :
    TimelineQuestBattle( 116, "SwornUponaLance", { 488.827f, 164.756f, 265.282f }, 2, 3 )
  {
  }
};

EXPOSE_SCRIPT( SwornUponaLance );
