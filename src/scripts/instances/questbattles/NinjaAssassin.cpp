#include "TimelineQuestBattle.h"

using namespace Sapphire;

class NinjaAssassin : public ScriptAPI::TimelineQuestBattle
{
public:
  NinjaAssassin() :
    TimelineQuestBattle( 124, "NinjaAssassin", { -210.0f, 0.0f, 687.0f }, 6, 7 )
  {
  }
};

EXPOSE_SCRIPT( NinjaAssassin );
