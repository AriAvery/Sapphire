#include "TimelineQuestBattle.h"

using namespace Sapphire;

class BigSolleretstoFill : public ScriptAPI::TimelineQuestBattle
{
public:
  BigSolleretstoFill() :
    TimelineQuestBattle( 140, "BigSolleretstoFill", { -787.669f, 113.209f, -588.726f }, 7, 8 )
  {
  }
};

EXPOSE_SCRIPT( BigSolleretstoFill );
