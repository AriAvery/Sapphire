#include "InteractiveQuestBattle.h"

using namespace Sapphire;

class WhenGnathsCry : public ScriptAPI::InteractiveQuestBattle
{
public:
  WhenGnathsCry() :
    InteractiveQuestBattle( 122, "WhenGnathsCry", { 233.049f, -101.016f, 619.142f }, 1, 2,
      {
        { 2005765, 5886231, 35, { 287.892f, -94.5907f, 606.653f } }
      } )
  {
  }
};

EXPOSE_SCRIPT( WhenGnathsCry );
