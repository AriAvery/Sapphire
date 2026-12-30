#include "TimelineQuestBattle.h"

using namespace Sapphire;

class CloseEncountersoftheVIthKind : public ScriptAPI::TimelineQuestBattle
{
public:
  CloseEncountersoftheVIthKind() :
    TimelineQuestBattle( 110, "CloseEncountersoftheVIthKind", { 243.869f, 16.7425f, 553.794f }, 3, 255 )
  {
  }

  void onDutyComplete( QuestBattle& instance, Entity::Player& player ) override
  {
    auto quest = player.getQuest( instance.getQuestId() );
    if( !quest || quest->getSeq() != 3 )
      return;

    TimelineQuestBattle::onDutyComplete( instance, player );
    // The guidance node moves to the next island after the battle.
    player.setInstanceReturn( 5890184 );
  }
};

EXPOSE_SCRIPT( CloseEncountersoftheVIthKind );
