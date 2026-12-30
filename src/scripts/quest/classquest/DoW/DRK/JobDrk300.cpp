#include "quest/classquest/JobUnlockQuest.h"

using namespace Sapphire;

// Our End
class JobDrk300 : public ScriptAPI::JobUnlockQuest
{
public:
  JobDrk300() : JobUnlockQuest( 67589 )
  {
    step( 0, Trigger::Talk, 1014873, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014876, { dialogue( 2 ) } );
    step( SeqFinish, Trigger::Talk, 1014875, { rewards( 5 ) } );
  }

  void completed( Entity::Player& player ) override
  {
    JobUnlockQuest::completed( player );
    if( !player.getLevelForClass( Common::ClassJob::Darkknight ) )
      player.setLevelForClass( 30, Common::ClassJob::Darkknight );
  }
};

EXPOSE_SCRIPT( JobDrk300 );
