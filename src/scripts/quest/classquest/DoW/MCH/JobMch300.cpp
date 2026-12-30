#include "quest/classquest/JobUnlockQuest.h"

using namespace Sapphire;

// Savior of Skysteel
class JobMch300 : public ScriptAPI::JobUnlockQuest
{
public:
  JobMch300() : JobUnlockQuest( 67232 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014577, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014731, { dialogue( 6 ) } );
    step( 3, Trigger::Talk, 1014733, { dialogue( 7 ) } ).count( Counter::AL, 3, 1 );
    step( 3, Trigger::Talk, 1014734, { dialogue( 9 ) } ).count( Counter::AL, 3, 2 );
    step( 3, Trigger::Talk, 1014735, { dialogue( 11 ) } ).count( Counter::AL, 3, 3 );
    step( 4, Trigger::Talk, 1014731, { dialogue( 13 ) } );
    step( SeqFinish, Trigger::Talk, 1014736, { rewards( 21 ) } );
  }

  void completed( Entity::Player& player ) override
  {
    JobUnlockQuest::completed( player );
    if( !player.getLevelForClass( Common::ClassJob::Machinist ) )
      player.setLevelForClass( 30, Common::ClassJob::Machinist );
  }
};

EXPOSE_SCRIPT( JobMch300 );
