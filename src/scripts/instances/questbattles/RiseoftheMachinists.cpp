#include "TimelineQuestBattle.h"

using namespace Sapphire;

class RiseoftheMachinists : public ScriptAPI::TimelineQuestBattle
{
public:
  RiseoftheMachinists() :
    TimelineQuestBattle( 130, "RiseoftheMachinists", { -646.521f, 97.3199f, -452.892f }, 3, 255 )
  {
  }
};

EXPOSE_SCRIPT( RiseoftheMachinists );
