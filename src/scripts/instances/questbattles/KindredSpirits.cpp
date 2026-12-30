#include "TimelineQuestBattle.h"

using namespace Sapphire;

class KindredSpirits : public ScriptAPI::TimelineQuestBattle
{
public:
  KindredSpirits() :
    TimelineQuestBattle( 138, "KindredSpirits", { 223.528f, 300.553f, -136.062f }, 2, 3 )
  {
  }
};

EXPOSE_SCRIPT( KindredSpirits );
