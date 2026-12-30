#include "quest/QuestRoute.h"

using namespace Sapphire;

// Fetters of Lament
class HeaVna706 : public ScriptAPI::QuestRoute
{
public:
  HeaVna706() : QuestRoute( 67204 )
  {
    step( 0, Trigger::Talk, 1012834, { prompt( 0 ), dialogue( 1 ) } );
    step( SeqFinish, Trigger::Talk, 2005465, { rewards( 3, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).travel( 402, 5860307 );
  }

  void completed( Entity::Player& player ) override
  {
    player.unlockMount( 50 ); // Midgardsormr
  }
};

EXPOSE_SCRIPT( HeaVna706 );
