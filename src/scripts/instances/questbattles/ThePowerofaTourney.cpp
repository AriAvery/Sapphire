#include "InteractiveQuestBattle.h"

using namespace Sapphire;

class ThePowerofaTourney : public ScriptAPI::InteractiveQuestBattle
{
public:
  ThePowerofaTourney() :
    InteractiveQuestBattle( 129, "ThePowerofaTourney", { 229.746f, 302.0f, -271.845f }, 2, 3,
      {
        { 2006369, 5888358, 50, { 224.928f, 302.062f, -289.607f } },
        { 2006370, 5888366, 50, { 223.115f, 302.479f, -166.613f } },
        { 2005848, 5888373, 50, { 269.825f, 302.937f, -190.875f } },
        { 2005849, 5888383, 61, { 215.015f, 311.971f, -233.447f } }
      } )
  {
  }
};

EXPOSE_SCRIPT( ThePowerofaTourney );
