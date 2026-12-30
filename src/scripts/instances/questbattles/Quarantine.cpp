#include "TimelineQuestBattle.h"

using namespace Sapphire;

class Quarantine : public ScriptAPI::TimelineQuestBattle
{
public:
  Quarantine() :
    TimelineQuestBattle( 113, "Quarantine", { 617.442f, -3.0527f, 161.794f }, 1, 2 )
  {
  }
};

EXPOSE_SCRIPT( Quarantine );
