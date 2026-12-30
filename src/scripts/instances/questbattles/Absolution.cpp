#include "TimelineQuestBattle.h"

using namespace Sapphire;

class Absolution : public ScriptAPI::TimelineQuestBattle
{
public:
  Absolution() :
    TimelineQuestBattle( 139, "Absolution", { -343.574f, 91.3863f, -560.494f }, 2, 255 )
  {
  }
};

EXPOSE_SCRIPT( Absolution );
