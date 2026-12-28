#include "quest/subquest/FieldQuest.h"

using namespace Sapphire;

// Out of House and Home
class SubWil064 : public ScriptAPI::FieldQuest
{
private:
  static constexpr auto Warin = 1001447;
  static constexpr auto Fissure = 2000268; // Narrow Fissure
  static constexpr auto Enemy0 = 3785130;
  static constexpr auto Enemy1 = 3785131;
  static constexpr auto Enemy2 = 3785134;

  static constexpr uint8_t Add1Bit = 1;
  static constexpr uint8_t Add2Bit = 2;

public:
  SubWil064() : FieldQuest( 65843, Warin, Warin, 13, TurnIn::Talk, Offer::Combined ) {}

  void onTalk( World::Quest& quest, Entity::Player& player, uint64_t actorId ) override
  {
    if( quest.getSeq() == Seq1 && actorId == Fissure )
    {
      eventMgr().playQuestScene( player, getId(), 1, NONE );
      return;
    }

    FieldQuest::onTalk( quest, player, actorId );
  }

  void onEventItem( World::Quest& quest, Entity::Player& player, uint64_t actorId ) override
  {
    if( quest.getSeq() != Seq1 || actorId != Fissure )
      return;

    eventMgr().playQuestScene( player, getId(), 2, NONE, bindSceneReturn( &SubWil064::onFissureItem ) );
  }

  void onBNpcKill( World::Quest& quest, Entity::BNpc& bnpc, Entity::Player& player ) override
  {
    if( quest.getSeq() != Seq1 || bnpc.getTriggerOwnerId() != player.getId() )
      return;

    const auto layout = bnpc.getLayoutId();
    if( layout == Enemy0 )
    {
      if( quest.getUI8AL() != 0 )
        return;

      quest.setUI8AL( 1 );
      spawnAdds( quest, player );
      return;
    }

    if( layout != Enemy1 && layout != Enemy2 )
      return;

    const auto bit = layout == Enemy1 ? Add1Bit : Add2Bit;
    if( quest.getUI8AL() == 0 || quest.getBitFlag16( bit ) )
      return;

    quest.setBitFlag16( bit, true );
    quest.setUI8AL( quest.getUI8AL() + 1 );
    if( quest.getUI8AL() == 3 )
    {
      quest = World::Quest( quest.getId(), SeqFinish, quest.getFlags() );
      eventMgr().sendNotice( player, getId(), 0, {} );
    }
  }

protected:
  void accept( World::Quest& quest ) override
  {
    quest.setUI8BH( 1 );
    FieldQuest::accept( quest );
  }

private:
  void onFissureItem( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
  {
    if( quest.getSeq() != Seq1 || result.errorCode != Common::EVENT_SCENE_SUCCESS )
      return;

    // Keep the fissure usable if the player leaves or loses the fight.
    if( !quest.getUI8AL() )
      spawnEnemy( player, Enemy0 );
    else
      spawnAdds( quest, player );
  }

  void spawnAdds( World::Quest& quest, Entity::Player& player )
  {
    if( !quest.getBitFlag16( Add1Bit ) )
      spawnEnemy( player, Enemy1 );
    if( !quest.getBitFlag16( Add2Bit ) )
      spawnEnemy( player, Enemy2 );
  }
};

EXPOSE_SCRIPT( SubWil064 );
