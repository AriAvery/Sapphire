#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Legend Continues
class JobMnk501 : public ScriptAPI::QuestRoute
{
public:
  JobMnk501() : QuestRoute( 67562 )
  {
    step( 0, Trigger::Talk, 1006749, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013971, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1013976 );
    step( 3, Trigger::Talk, 1013977 )
      .ambush( 1, { 5899793 } );
    step( 4, Trigger::Talk, 1013977 );
    step( 5, Trigger::Talk, 1013978 )
      .ambush( 1, { 5899799, 5899800 } ).countDefeats( Counter::AL, 0 );
    step( 6, Trigger::Talk, 1013978 );
    step( 7, Trigger::Talk, 1014111 );
    step( SeqFinish, Trigger::Talk, 1013971, { rewards( 27 ) } );
  }
};

EXPOSE_SCRIPT( JobMnk501 );
