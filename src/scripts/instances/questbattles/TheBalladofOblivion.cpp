#include "TimelineQuestBattle.h"

using namespace Sapphire;

class TheBalladofOblivion : public ScriptAPI::TimelineQuestBattle
{
public:
  TheBalladofOblivion() :
    TimelineQuestBattle( 133, "TheBalladofOblivion", { -225.477f, 17.855f, -830.527f }, 3, 4 )
  {
  }
};

EXPOSE_SCRIPT( TheBalladofOblivion );
