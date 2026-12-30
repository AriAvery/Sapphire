#include "InteractiveQuestBattle.h"

using namespace Sapphire;

class SpearheadingInitiatives : public ScriptAPI::InteractiveQuestBattle
{
public:
  SpearheadingInitiatives() :
    InteractiveQuestBattle( 119, "SpearheadingInitiatives", { 261.163f, 302.479f, -316.854f }, 2, 3,
      {
        { 2005632, 5883708, 3, { 260.896f, 359.0f, -675.919f } }
      } )
  {
  }
};

EXPOSE_SCRIPT( SpearheadingInitiatives );
