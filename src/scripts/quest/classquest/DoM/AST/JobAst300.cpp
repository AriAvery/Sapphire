#include "quest/classquest/JobUnlockQuest.h"

using namespace Sapphire;

// Stairway to the Heavens
class JobAst300 : public ScriptAPI::JobUnlockQuest
{
public:
  JobAst300() : JobUnlockQuest( 67548 )
  {
    step( 0, Trigger::Talk, 1012222, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1012222, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1012221, { dialogue( 3 ) } ).count( Counter::AL, 3, 1 );
    step( 2, Trigger::Talk, 1012223, { dialogue( 5 ) } ).count( Counter::AL, 3, 2 );
    step( 2, Trigger::Talk, 1012224, { dialogue( 7 ) } ).count( Counter::AL, 3, 3 );
    step( 3, Trigger::Talk, 1012222, { dialogue( 9 ) } );
    step( 4, Trigger::Talk, 1014980, { dialogue( 14 ) } );
    step( 5, Trigger::Talk, 1014931, { dialogue( 18 ) } );
    step( SeqFinish, Trigger::Talk, 1014925, { rewards( 21 ) } );
  }

  void completed( Entity::Player& player ) override
  {
    JobUnlockQuest::completed( player );
    if( !player.getLevelForClass( Common::ClassJob::Astrologian ) )
      player.setLevelForClass( 30, Common::ClassJob::Astrologian );
  }
};

EXPOSE_SCRIPT( JobAst300 );
