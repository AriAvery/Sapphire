#include "InteractiveQuestBattle.h"

using namespace Sapphire;

class HeroicReprise : public ScriptAPI::InteractiveQuestBattle
{
public:
  HeroicReprise() :
    InteractiveQuestBattle( 136, "HeroicReprise", { -122.119f, -30.1952f, 303.741f }, 5, 6,
      {
        { 2005823, 5892004, 39, { -72.8243f, -22.2673f, 264.87f } }
      } )
  {
  }
};

EXPOSE_SCRIPT( HeroicReprise );
