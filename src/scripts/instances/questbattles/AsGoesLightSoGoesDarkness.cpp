#include "InteractiveQuestBattle.h"

using namespace Sapphire;

class AsGoesLightSoGoesDarkness : public ScriptAPI::InteractiveQuestBattle
{
public:
  AsGoesLightSoGoesDarkness() :
    InteractiveQuestBattle( 150, "AsGoesLightSoGoesDarkness", { -15.819f, -300.008f, 29.4956f }, 1, 2,
      {
        { 2006752, 6153827, 34, { -52.2622f, -300.001f, -27.8783f } },
        { 2006752, 6153828, 34, { 56.9603f, -299.985f, -73.6578f } }
      } )
  {
  }
};

EXPOSE_SCRIPT( AsGoesLightSoGoesDarkness );
