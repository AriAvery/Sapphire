#include "TimelineQuestBattle.h"

using namespace Sapphire;

class SecuringtheLocks : public ScriptAPI::TimelineQuestBattle
{
public:
  SecuringtheLocks() :
    TimelineQuestBattle( 128, "SecuringtheLocks", { 234.154f, 251.789f, 127.245f }, 5, 6 )
  {
  }
};

EXPOSE_SCRIPT( SecuringtheLocks );
