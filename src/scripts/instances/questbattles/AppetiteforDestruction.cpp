#include "TimelineQuestBattle.h"

using namespace Sapphire;

class AppetiteforDestruction : public ScriptAPI::TimelineQuestBattle
{
public:
  AppetiteforDestruction() :
    TimelineQuestBattle( 132, "AppetiteforDestruction", { -97.2332f, 15.9183f, -249.779f }, 2, 255 )
  {
  }
};

EXPOSE_SCRIPT( AppetiteforDestruction );
