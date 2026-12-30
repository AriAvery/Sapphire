#include "TimelineQuestBattle.h"

using namespace Sapphire;

class FeatherintheCap : public ScriptAPI::TimelineQuestBattle
{
public:
  FeatherintheCap() :
    TimelineQuestBattle( 121, "FeatherintheCap", { 737.926f, -41.0998f, -29.4672f }, 4, 255 )
  {
  }
};

EXPOSE_SCRIPT( FeatherintheCap );
