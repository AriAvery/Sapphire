#include "TimelineQuestBattle.h"

using namespace Sapphire;

class ThisLittleSwordofMine : public ScriptAPI::TimelineQuestBattle
{
public:
  ThisLittleSwordofMine() :
    TimelineQuestBattle( 125, "ThisLittleSwordofMine", { 454.0f, 131.0f, -840.0f }, 5, 6 )
  {
  }
};

EXPOSE_SCRIPT( ThisLittleSwordofMine );
