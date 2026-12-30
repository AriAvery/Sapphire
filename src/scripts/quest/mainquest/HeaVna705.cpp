#include "quest/QuestRoute.h"

using namespace Sapphire;

// Close Encounters of the VIth Kind
class HeaVna705 : public ScriptAPI::QuestRoute
{
public:
  HeaVna705() : QuestRoute( 67203 )
  {
    step( 0, Trigger::Talk, 1014850, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1012829, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1012827, { dialogue( 6 ) } )
      .ambush( 1, { 5867945, 5867947, 5867948, 5867949, 5867950, 5867951, 5867952 } ).countDefeats( Counter::AL, 0 );
    step( 3, Trigger::Talk, 1012827, { prompt( 15 ) } ).challenge( 110 );
    step( SeqFinish, Trigger::Talk, 1012834, { rewards( 17 ) } );
  }
};

EXPOSE_SCRIPT( HeaVna705 );
