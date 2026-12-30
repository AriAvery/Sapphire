#include "InteractiveQuestBattle.h"

using namespace Sapphire;

class SlingsandArrows : public ScriptAPI::InteractiveQuestBattle
{
public:
  SlingsandArrows() :
    InteractiveQuestBattle( 144, "SlingsandArrows", { -26.03f, 34.7556f, -23.6745f }, 5, 255,
      {
        { 2006045, 5901659, 45, { 15.7869f, 33.1578f, 34.242f } }
      } )
  {
  }
};

EXPOSE_SCRIPT( SlingsandArrows );
