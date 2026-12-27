#include "quest/QuestRoute.h"

using namespace Sapphire;

// Celestial Radiance
class JobRel003 : public ScriptAPI::QuestRoute
{
public:
  JobRel003() : QuestRoute( 66998 )
  {
    step( 0, Trigger::Talk, 1008948, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 1, Trigger::Talk, 1001425, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1009151, { dialogue( 4, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 3, Trigger::Talk, 1001304, { dialogue( 5 ) } );
    step( SeqFinish, Trigger::Talk, 1009151, { prompt( 7 ), rewards( 8, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).deliver( { { 7885, 3 } }, true );
  }
};

EXPOSE_SCRIPT( JobRel003 );
