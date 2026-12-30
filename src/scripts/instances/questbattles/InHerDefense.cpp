#include "TimelineQuestBattle.h"

using namespace Sapphire;

class InHerDefense : public ScriptAPI::TimelineQuestBattle
{
public:
  InHerDefense() :
    TimelineQuestBattle( 131, "InHerDefense", { 238.252f, 64.6908f, -23.0226f }, 5, 6 )
  {
  }
};

EXPOSE_SCRIPT( InHerDefense );
