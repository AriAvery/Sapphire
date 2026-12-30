#include "InteractiveQuestBattle.h"

using namespace Sapphire;

class DeclarationofBlood : public ScriptAPI::InteractiveQuestBattle
{
public:
  DeclarationofBlood() :
    InteractiveQuestBattle( 137, "DeclarationofBlood", { -119.934f, 3.1578f, 706.164f }, 2, 3,
      {
        { 2006340, 5928033, 7, { -148.829f, 3.5158f, 671.529f } }
      } )
  {
  }
};

EXPOSE_SCRIPT( DeclarationofBlood );
