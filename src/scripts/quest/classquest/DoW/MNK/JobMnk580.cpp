#include "quest/QuestRoute.h"

using namespace Sapphire;

// Stop the Senseless Killing
class JobMnk580 : public ScriptAPI::QuestRoute
{
public:
  JobMnk580() : QuestRoute( 67566 )
  {
    step( 0, Trigger::Talk, 1013971, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014005, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 2005967 ).interact( 1 )
      .ambush( 1, { 5900052, 5900053, 5900054 } ).countDefeats( Counter::AL, 0 );
    step( 3, Trigger::Talk, 1014006 );
    step( 4, Trigger::Talk, 1014007 );
    step( 5, Trigger::Emote, 1014010 ).when( 34 );
    step( SeqFinish, Trigger::Talk, 1013971, { rewards( 22 ) } );
  }
};

EXPOSE_SCRIPT( JobMnk580 );
