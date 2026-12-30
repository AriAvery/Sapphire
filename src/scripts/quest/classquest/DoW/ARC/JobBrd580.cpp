#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Saint of Song
class JobBrd580 : public ScriptAPI::QuestRoute
{
public:
  JobBrd580() : QuestRoute( 67253 )
  {
    step( 0, Trigger::Talk, 1014232, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014270, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014262 );
    step( 3, Trigger::Talk, 1014264 );
    step( 4, Trigger::Talk, 1012077 );
    step( 5, Trigger::Talk, 1014266 );
    step( 6, Trigger::Talk, 2006302 ).interact( 1 )
      .ambush( 1, { 5909900, 5909901 } ).countDefeats( Counter::AL, 0 );
    step( 7, Trigger::Talk, 2006303 ).interact( 1 )
      .ambush( 1, { 5909903, 5909904, 5909905 } ).countDefeats( Counter::AL, 0 );
    step( 8, Trigger::Talk, 2006304 ).interact( 1 )
      .ambush( 1, { 5909906, 5909907 } ).countDefeats( Counter::AL, 0 );
    step( 9, Trigger::Talk, 2006381 ).interact( 1 );
    step( SeqFinish, Trigger::Talk, 1012077, { rewards( 35 ) } );
  }
};

EXPOSE_SCRIPT( JobBrd580 );
