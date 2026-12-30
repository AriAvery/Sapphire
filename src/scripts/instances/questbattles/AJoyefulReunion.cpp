#include "TimelineQuestBattle.h"

using namespace Sapphire;

class AJoyefulReunion : public ScriptAPI::TimelineQuestBattle
{
public:
  AJoyefulReunion() :
    TimelineQuestBattle( 118, "AJoyefulReunion", { 324.325f, 161.225f, 124.405f }, 4, 5 )
  {
  }
};

EXPOSE_SCRIPT( AJoyefulReunion );
