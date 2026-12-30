#include "TimelineQuestBattle.h"

using namespace Sapphire;

class TheDefiantOnes : public ScriptAPI::TimelineQuestBattle
{
public:
  TheDefiantOnes() :
    TimelineQuestBattle( 126, "TheDefiantOnes", { 386.148f, -18.8825f, 274.495f }, 1, 2 )
  {
  }
};

EXPOSE_SCRIPT( TheDefiantOnes );
