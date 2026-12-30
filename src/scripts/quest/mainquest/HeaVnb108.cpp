#include "quest/QuestRoute.h"

using namespace Sapphire;

// As Goes Light, So Goes Darkness
class HeaVnb108 : public ScriptAPI::QuestRoute
{
public:
  HeaVnb108() : QuestRoute( 67699 )
  {
    step( 0, Trigger::Talk, 1016008, { prompt( 0 ), dialogue( 1, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 1, Trigger::Talk, 1016034, { prompt( 6 ) } ).challenge( 150 );
    step( 2, Trigger::Territory, 419, { dialogue( 22, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 3, Trigger::Talk, 1016049, { dialogue( 24 ) } ).travel( 433, 5873484 );
    step( SeqFinish, Trigger::Talk, 1016050, { dialogue( 34, HIDE_HOTBAR | CONDITION_CUTSCENE ), rewards( 35 ), dialogue( 36, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
  }
};

EXPOSE_SCRIPT( HeaVnb108 );
