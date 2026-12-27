#include "quest/QuestRoute.h"

using namespace Sapphire;

// Method in His Malice
class JobRel013 : public ScriptAPI::QuestRoute
{
public:
  JobRel013() : QuestRoute( 65895 )
  {
    step( 0, Trigger::Talk, 1010810, { prompt( 0 ), dialogue( 1 ) } );
    awaitDuty( 1 );
    step( 2, Trigger::Talk, 1010810, { prompt( 2 ), dialogue( 3 ) } );
    awaitDuty( 3 );
    step( 4, Trigger::Talk, 1010810, { prompt( 4 ), dialogue( 5 ) } );
    awaitDuty( 5 );
    step( 6, Trigger::Talk, 1010810, { prompt( 6 ), dialogue( 7 ) } );
    awaitDuty( 7 );
    step( 8, Trigger::Talk, 1010810, { prompt( 8 ), dialogue( 9 ) } );
    step( 9, Trigger::Talk, 1010810, { prompt( 10 ), dialogue( 11 ) } ).deliver( { { 9514, 1, true }, { 9515, 1, true } } );
    step( SeqFinish, Trigger::Talk, 1010810, { prompt( 12 ), rewards( 13, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).deliver( { { 9539, 1 }, { 9540, 1 }, { 9543, 1 } } );
  }
};

EXPOSE_SCRIPT( JobRel013 );
