#include "TimelineQuestBattle.h"

using namespace Sapphire;

class AFlarefortheDramatic : public ScriptAPI::TimelineQuestBattle
{
public:
  AFlarefortheDramatic() :
    TimelineQuestBattle( 148, "AFlarefortheDramatic", { 265.f, 232.54f, 742.f }, 1, 2 )
  {
  }
};

EXPOSE_SCRIPT( AFlarefortheDramatic );
