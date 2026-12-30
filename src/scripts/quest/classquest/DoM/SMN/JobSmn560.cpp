#include "quest/QuestRoute.h"

using namespace Sapphire;

// Mad, Bad, and Ebon-clad
class JobSmn560 : public ScriptAPI::QuestRoute
{
public:
  JobSmn560() : QuestRoute( 67639 )
  {
    step( 0, Trigger::Talk, 1014028, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014033, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 2005972, { dialogue( 6 ) } ).interact( 50 );
    step( 3, Trigger::Talk, 2005974 ).interact( 35 )
      .ambush( 1, { 5923260, 5923261 } ).guardedBy( 5899892 );
    step( 4, Trigger::Talk, 1014034, { dialogue( 29 ) } );
    step( SeqFinish, Trigger::Talk, 1014028, { rewards( 35 ) } );
  }
};

EXPOSE_SCRIPT( JobSmn560 );
