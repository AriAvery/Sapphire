#include "TimelineQuestBattle.h"

using namespace Sapphire;

class TheHandsofFate : public ScriptAPI::TimelineQuestBattle
{
public:
  TheHandsofFate() :
    TimelineQuestBattle( 141, "TheHandsofFate", { -369.233f, 147.343f, 59.1885f }, 3, 4 )
  {
  }
};

EXPOSE_SCRIPT( TheHandsofFate );
