#include "TimelineQuestBattle.h"

using namespace Sapphire;

class DragoonsFate : public ScriptAPI::TimelineQuestBattle
{
public:
  DragoonsFate() :
    TimelineQuestBattle( 142, "DragoonsFate", { -504.384f, 120.621f, -313.319f }, 4, 255 )
  {
  }
};

EXPOSE_SCRIPT( DragoonsFate );
