#include "../../TrainingQuest.h"
#include "quest/subquest/QuestEnemy.h"

using namespace Sapphire;

// Questions and Lancers
class ClsLnc005 : public ScriptAPI::TrainingQuest
{
  static constexpr uint32_t BloodBat = 3783324;
  static constexpr uint8_t BatCount = 5;

  void lureBats( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
  {
    if( result.errorCode != Common::EVENT_SCENE_SUCCESS || quest.getSeq() != Seq2 ||
        player.getClass() != Common::ClassJob::Lancer || player.getTerritoryTypeId() != 152 )
      return;
    auto zone = teriMgr().getTerritoryByGuId( player.getTerritoryId() );
    if( !zone )
      return;

    // All five share one layout. Count live actors separately from saved
    // kills so a retry replaces missing bats without duplicating survivors.
    unsigned accounted = quest.getUI8AL();
    auto owner = player.getAsPlayer();
    for( const auto& [ id, bat ] : zone->getBNpcs() )
    {
      if( bat->getLayoutId() != BloodBat || bat->getTriggerOwnerId() != player.getId() || !bat->isAlive() )
        continue;
      ++accounted;
      if( !bat->hateListHasActor( owner ) )
      {
        bat->setOwner( owner );
        bat->hateListAdd( owner, 1 );
      }
    }

    const Common::Vector3 offsets[ BatCount ] = {
      { 0.f, 0.f, 0.f }, { 1.5f, 0.f, 0.f }, { -1.5f, 0.f, 0.f }, { 0.f, 0.f, 1.5f }, { 0.f, 0.f, -1.5f }
    };
    for( ; accounted < BatCount; ++accounted )
    {
      auto bat = ScriptAPI::makeQuestEnemy( *zone, player, getId(), BloodBat );
      if( !bat )
        return;
      bat->setPos( bat->getSpawnPos() + offsets[ accounted ], false );
      zone->pushActor( bat );
      Common::Service< World::Manager::QuestMgr >::ref().trackEnemy( getId(), bat );
      bat->hateListAdd( owner, 1 );
    }
    quest.setBitFlag8( 1, true );
  }

public:
  ClsLnc005() : TrainingQuest( 65974, 1000254, 1000254, 33, TurnIn::Talk, Offer::Combined )
  {
  }

  void onTalk( World::Quest& quest, Entity::Player& player, uint64_t actorId ) override
  {
    if( player.getClass() != Common::ClassJob::Lancer )
      return;

    const auto seq = quest.getSeq();
    if( seq == Seq1 && actorId == 1000756 )
      advance( quest, player, 1, Seq2, 1 );
    else if( seq == Seq2 && actorId == 2000963 )
      eventMgr().playQuestScene( player, getId(), 2, NONE );
    else if( seq == Seq3 && actorId == 1000756 )
      advance( quest, player, 14, Seq4 );
    else if( seq == Seq4 && actorId == 1000590 )
      // GetEventItems reuses BH for mead after the blood step. BL is now blood.
      advance( quest, player, 15, 5, 1 );
    else if( seq == 5 && actorId == 2000921 )
      eventMgr().playQuestScene( player, getId(), 16, NONE );
    else if( seq == 6 && actorId == 1000590 )
      advance( quest, player, 19, 7 );
    else if( seq == 7 && actorId == 1002815 )
      advance( quest, player, 20, 8 );
    else if( seq == 9 && actorId == 2000922 )
    {
      if( quest.getUI8BL() == 6 )
        eventMgr().playQuestScene( player, getId(), 25, HIDE_HOTBAR,
          [ this ]( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result ) {
            if( quest.getSeq() == 9 && confirmed( result ) )
              ambush( quest, player, 26, 3781827 );
          } );
    }
    else if( seq == 10 && actorId == 1002815 )
      advance( quest, player, 29, SeqFinish );
    else
      FieldQuest::onTalk( quest, player, actorId );
  }

  void onEventItem( World::Quest& quest, Entity::Player& player, uint64_t actorId ) override
  {
    if( player.getClass() != Common::ClassJob::Lancer )
      return;
    if( quest.getSeq() == Seq2 && actorId == 2000963 )
      eventMgr().playQuestScene( player, getId(), 3, NONE, bindSceneReturn( &ClsLnc005::lureBats ) );
    else if( quest.getSeq() == 5 && actorId == 2000921 && quest.getUI8BH() == 1 )
      advance( quest, player, 17, 6 );
  }

  void onTriggerOwnerDeaggro( World::Quest& quest, Entity::BNpc& enemy, Entity::Player& player ) override
  {
    if( quest.getSeq() == Seq2 && enemy.getLayoutId() == BloodBat && enemy.isAlive() &&
        enemy.getTriggerOwnerId() == player.getId() )
      quest.setBitFlag8( 1, false );
  }

  void onBNpcKill( World::Quest& quest, Entity::BNpc& enemy, Entity::Player& player ) override
  {
    if( player.getClass() != Common::ClassJob::Lancer )
      return;
    if( quest.getSeq() == 8 && enemy.getBNpcBaseId() == 17 )
    {
      quest.setUI8AL( quest.getUI8AL() + 1 );
      // From sequence 8, BL counts balloon fingers and CH is spoken blood.
      quest.setUI8BL( quest.getUI8AL() );
      eventMgr().sendNotice( player, getId(), 7, { quest.getUI8AL(), 6, player.getQuestItemIcon( 2000233 ) } );
      if( quest.getUI8AL() >= 6 )
      {
        quest.setUI8AL( 0 );
        quest.setSeq( 9 );
      }
      return;
    }
    if( enemy.getTriggerOwnerId() != player.getId() )
      return;
    if( quest.getSeq() == Seq2 && enemy.getLayoutId() == BloodBat )
    {
      quest.setUI8AL( quest.getUI8AL() + 1 );
      if( quest.getUI8AL() < BatCount )
        return;
      quest.setUI8AL( 0 );
      quest.setUI8BH( 0 );
      quest.setBitFlag8( 1, false );
      quest.setSeq( Seq3 );
    }
    else if( quest.getSeq() == 9 && enemy.getLayoutId() == 3781827 )
    {
      quest.setUI8BL( 0 );
      quest.setSeq( 10 );
    }
  }
};

EXPOSE_SCRIPT( ClsLnc005 );
