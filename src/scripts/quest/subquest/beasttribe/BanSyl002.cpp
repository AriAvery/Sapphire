#include "quest/QuestRoute.h"

using namespace Sapphire;

// Voyce of Concern
class BanSyl002 : public ScriptAPI::QuestRoute
{
public:
  BanSyl002() : QuestRoute( 66789 )
  {
    step( 0, Trigger::Talk, 1005564, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2002864, { dialogue( 7, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).interact( 11 ).restoreView();
    step( 2, Trigger::Talk, 1005570, { dialogue( 9 ) } ).interact( 35 );
    step( 3, Trigger::Talk, 1005565, { dialogue( 10, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( SeqFinish, Trigger::Talk, 1005564, { rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( BanSyl002 );
