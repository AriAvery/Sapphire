#include "InteractiveQuestBattle.h"

using namespace Sapphire;

class FortuneFavorstheBole : public ScriptAPI::InteractiveQuestBattle
{
public:
  FortuneFavorstheBole() :
    InteractiveQuestBattle( 143, "FortuneFavorstheBole", { 185.446f, 14.3142f, 49.154f }, 1, 255,
      {
        { 2005959, 5898834, 22, { 136.801f, 18.8951f, 75.564f } },
        { 2005960, 5898836, 22, { 105.079f, 24.0258f, 173.887f } },
        { 2005961, 5898837, 22, { 46.3235f, 24.97f, 132.76f } },
        { 2005962, 5898840, 22, { 75.653f, 23.7482f, 200.252f } },
        { 2005963, 5898841, 22, { 47.0823f, 19.4401f, 217.822f } },
        { 2005964, 5898842, 22, { 56.6401f, 12.5266f, 280.343f } }
      } )
  {
  }
};

EXPOSE_SCRIPT( FortuneFavorstheBole );
