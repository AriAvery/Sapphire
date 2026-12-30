#include "quest/QuestRoute.h"

using namespace Sapphire;

// Requiem on Ice
class JobBrd540 : public ScriptAPI::QuestRoute
{
public:
  JobBrd540() : QuestRoute( 67251 )
  {
    step( 0, Trigger::Talk, 1014216, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014227, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014233 );
    step( 3, Trigger::Talk, 1014246 );
    step( 4, Trigger::Talk, 2006301 ).interact( 1 )
      .ambush( 1, { 5909811, 5909812 } ).countDefeats( Counter::AL, 0 );
    step( 5, Trigger::Talk, 1014230 );
    step( 6, Trigger::Emote, 1014242 ).when( 31 );
    step( 7, Trigger::Talk, 1014230 );
    step( SeqFinish, Trigger::Talk, 1014232, { rewards( 39 ) } );
  }
};

EXPOSE_SCRIPT( JobBrd540 );
