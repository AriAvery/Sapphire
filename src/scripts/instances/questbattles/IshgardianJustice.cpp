#include "InteractiveQuestBattle.h"

using namespace Sapphire;

class IshgardianJustice : public ScriptAPI::InteractiveQuestBattle
{
public:
  IshgardianJustice() :
    InteractiveQuestBattle( 145, "IshgardianJustice", { 166.686f, -9.2349f, -70.7548f }, 4, 5,
      {
        { 2006125, 5910084, 34, { 137.239f, 14.5531f, -150.329f } }
      } )
  {
  }
};

EXPOSE_SCRIPT( IshgardianJustice );
