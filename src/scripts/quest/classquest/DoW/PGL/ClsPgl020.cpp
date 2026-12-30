#include "quest/QuestRoute.h"

using namespace Sapphire;

// Way of the Pugilist
class ClsPgl020 : public ScriptAPI::QuestRoute
{
public:
  ClsPgl020() : QuestRoute( 66069 )
  {
    step( 0, Trigger::Talk, 1001286, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1003817, { prompt( 2 ) } );
    step( 2, Trigger::Kill, 351 ).when( 262 ).count( Counter::AL, 3 );
    step( 2, Trigger::Kill, 385 ).when( 632 ).count( Counter::BH, 3 );
    step( 2, Trigger::Kill, 205 ).when( 318 ).count( Counter::BL, 3 );
    step( SeqFinish, Trigger::Talk, 1003817, { dialogue( 3 ), rewards( 4 ) } );
  }

private:
  void completed( Entity::Player& player ) override
  {
    player.setRewardFlag( Common::UnlockEntry::HuntingLog );
  }
};

EXPOSE_SCRIPT( ClsPgl020 );
