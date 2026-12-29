#include "quest/QuestRoute.h"

using namespace Sapphire;

// Hallo Halatali
class SubWil140 : public ScriptAPI::QuestRoute
{
public:
  SubWil140() : QuestRoute( 66233 )
  {
    step( 0, Trigger::Talk, 1005021, { prompt( 0 ) } );
    step( SeqFinish, Trigger::Talk, 1004582, { rewards( 1 ) } );
  }

  void completed( Entity::Player& player ) override
  {
    player.getDutyProgress().unlock( player, 7 );
  }
};

EXPOSE_SCRIPT( SubWil140 );
