#include "TimelineQuestBattle.h"

using namespace Sapphire;

class EwerRight : public ScriptAPI::TimelineQuestBattle
{
public:
  EwerRight() :
    TimelineQuestBattle( 120, "EwerRight", { -159.987f, 39.9352f, -193.723f }, 3, 4 )
  {
  }
};

EXPOSE_SCRIPT( EwerRight );
