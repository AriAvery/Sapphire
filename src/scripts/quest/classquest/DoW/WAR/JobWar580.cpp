#include "quest/QuestRoute.h"

using namespace Sapphire;

// Slap an' Chop
class JobWar580 : public ScriptAPI::QuestRoute
{
public:
  JobWar580() : QuestRoute( 66134 )
  {
    step( 0, Trigger::Talk, 1013279, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013339, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014284 );
    step( 3, Trigger::Emote, 1014284 ).when( 111 );
    step( 4, Trigger::Talk, 1013304 );
    step( 5, Trigger::Talk, 1013310 )
      .ambush( 1, { 5872056, 5872058, 5872059 } );
    step( 6, Trigger::Talk, 1013310 )
      .ambush( 1, { 5872060, 5872061, 5872062 } );
    step( 7, Trigger::Talk, 1013307 )
      .ambush( 1, { 5872063, 5872064, 5872065 } );
    step( SeqFinish, Trigger::Talk, 1013279, { rewards( 64 ) } );
  }
};

EXPOSE_SCRIPT( JobWar580 );
