#include "quest/QuestRoute.h"

using namespace Sapphire;

// An Eye on the Inside
class BanAma004 : public ScriptAPI::QuestRoute
{
public:
  BanAma004() : QuestRoute( 66756 )
  {
    step( 0, Trigger::Talk, 1005553, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006217, { dialogue( 2, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 2, Trigger::Talk, 1005587, { dialogue( 3, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 3, Trigger::Talk, 1005587 ).ambush( 1, { 4508674, 4508675, 4508676 } );
    step( 4, Trigger::Talk, 1005587, { dialogue( 14 ), dialogue( 15, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 5, Trigger::Talk, 1006217, { dialogue( 20 ) } );
    step( 6, Trigger::Talk, 1005553, { dialogue( 25 ) } );
    step( 7, Trigger::Talk, 2002968 ).interact( 50 ).count( Counter::AH, 4, 1 ).ambush( 9, { 4508677 } ).collect( Counter::CL ).give( Counter::CL, 4 );
    step( 7, Trigger::Talk, 2002969 ).interact( 50 ).count( Counter::AH, 4, 2 ).ambush( 10, { 4508678 } ).collect( Counter::CL ).give( Counter::CL, 4 );
    step( 7, Trigger::Talk, 2002970 ).interact( 50 ).count( Counter::AH, 4, 3 ).ambush( 11, { 4508679 } ).collect( Counter::CL ).give( Counter::CL, 4 );
    step( 7, Trigger::Talk, 2002971 ).interact( 50 ).count( Counter::AH, 4, 4 ).ambush( 12, { 4508680 } ).collect( Counter::CL ).give( Counter::CL, 4 );
    step( 8, Trigger::Talk, 2002972, { dialogue( 34, NONE ) } ).withoutProgress();
    step( 8, Trigger::UseItem, 2002972 ).count( Counter::AH, 4, 1 ).spend( Counter::CL );
    step( 8, Trigger::Talk, 2002973, { dialogue( 36, NONE ) } ).withoutProgress();
    step( 8, Trigger::UseItem, 2002973 ).count( Counter::AH, 4, 2 ).spend( Counter::CL );
    step( 8, Trigger::Talk, 2002974, { dialogue( 38, NONE ) } ).withoutProgress();
    step( 8, Trigger::UseItem, 2002974 ).count( Counter::AH, 4, 3 ).spend( Counter::CL );
    step( 8, Trigger::Talk, 2002975, { dialogue( 40, NONE ) } ).withoutProgress();
    step( 8, Trigger::UseItem, 2002975 ).count( Counter::AH, 4, 4 ).spend( Counter::CL );
    step( SeqFinish, Trigger::Talk, 1005553, { rewards( 46, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( BanAma004 );
