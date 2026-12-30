#include "quest/QuestRoute.h"

using namespace Sapphire;

// Let's Talk about Sects
class JobMnk520 : public ScriptAPI::QuestRoute
{
public:
  JobMnk520() : QuestRoute( 67563 )
  {
    step( 0, Trigger::Talk, 1013971, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013982, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1013984 );
    step( 3, Trigger::Range, 5925722 )
      .ambush( 1, { 5899946, 5899948 } ).countDefeats( Counter::AL, 0 );
    step( 4, Trigger::Talk, 1013987 );
    step( 5, Trigger::Range, 5925723 )
      .ambush( 1, { 5899952, 5899953 } ).countDefeats( Counter::AL, 0 );
    step( 6, Trigger::Talk, 1013990 );
    step( 7, Trigger::Range, 5925724 )
      .ambush( 1, { 5899959, 5899960, 5899961 } ).countDefeats( Counter::AL, 0 );
    step( 8, Trigger::Talk, 1013994 );
    step( SeqFinish, Trigger::Talk, 1013971, { rewards( 41 ) } );
  }
};

EXPOSE_SCRIPT( JobMnk520 );
