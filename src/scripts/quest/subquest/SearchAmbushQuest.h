#pragma once

#include "QuestEnemy.h"
#include <Actor/BNpc.h>
#include <Actor/Player.h>
#include <Manager/EventMgr.h>
#include <Manager/TerritoryMgr.h>
#include <ScriptObject.h>
#include <Territory/Territory.h>

namespace Sapphire::ScriptAPI
{
  // Quests that open with a search action and a single player-owned ambush.
  class SearchAmbushQuest : public QuestScript
  {
  public:
    SearchAmbushQuest( uint32_t questId, uint32_t giver, uint32_t object, uint32_t enemyLayout, uint8_t nextSeq,
                       uint16_t searchScene = 100 ) :
      QuestScript( questId ),
      m_giver( giver ),
      m_object( object ),
      m_enemyLayout( enemyLayout ),
      m_nextSeq( nextSeq ),
      m_searchScene( searchScene )
    {
    }

    void onTalk( World::Quest& quest, Entity::Player& player, uint64_t actorId ) override
    {
      if( quest.getSeq() == Seq0 && actorId == m_giver )
        eventMgr().playQuestScene( player, getId(), 0, HIDE_HOTBAR, bindSceneReturn( &SearchAmbushQuest::onOffer ) );
      else if( quest.getSeq() == Seq1 && actorId == m_object )
      {
        auto pZone = teriMgr().getTerritoryByGuId( player.getTerritoryId() );
        if( !pZone )
          return;

        // A live spawn is transient. A saved search flag would block retries after a restart.
        auto pEnemy = pZone->getActiveBNpcByLayoutIdAndTriggerOwner( m_enemyLayout, player.getId() );
        if( pEnemy && pEnemy->hateListHasActor( player.getAsPlayer() ) )
          return;

        eventMgr().eventActionStart( player, getId(), EventActionSearch,
          [ this ]( Entity::Player& player, uint32_t eventId, uint64_t additional )
          {
            eventMgr().playQuestScene( player, eventId, m_searchScene, NONE, bindSceneReturn( &SearchAmbushQuest::onSearch ) );
          }, nullptr, 0 );
      }
    }

    void onBNpcKill( World::Quest& quest, Entity::BNpc& bnpc, Entity::Player& player ) override
    {
      if( quest.getSeq() != Seq1 || bnpc.getLayoutId() != m_enemyLayout || bnpc.getTriggerOwnerId() != player.getId() )
        return;

      eventMgr().sendEventNotice( player, getId(), 0, 0 );
      quest.setSeq( m_nextSeq );
    }

  protected:
    enum Sequence : uint8_t
    {
      Seq0 = 0,
      Seq1 = 1,
      Seq2 = 2,
      SeqFinish = 255,
    };

    static constexpr uint32_t EventActionSearch = 1;

    void onReward( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
    {
      if( quest.getSeq() == SeqFinish && result.errorCode == Common::EVENT_SCENE_SUCCESS &&
          result.numOfResults && result.getResult( 0 ) == 1 )
        player.finishQuest( getId(), result.getResult( 1 ) );
    }

  private:
    void onOffer( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
    {
      if( quest.getSeq() == Seq0 && result.errorCode == Common::EVENT_SCENE_SUCCESS &&
          result.numOfResults && result.getResult( 0 ) == 1 )
        quest.setSeq( Seq1 );
    }

    void onSearch( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
    {
      if( quest.getSeq() != Seq1 || result.errorCode != Common::EVENT_SCENE_SUCCESS )
        return;

      auto pZone = teriMgr().getTerritoryByGuId( player.getTerritoryId() );
      if( !pZone )
        return;

      auto pEnemy = pZone->getActiveBNpcByLayoutIdAndTriggerOwner( m_enemyLayout, player.getId() );
      if( !pEnemy )
      {
        pEnemy = makeQuestEnemy( *pZone, player, getId(), m_enemyLayout, m_object );
        if( !pEnemy )
          return;
        pZone->pushActor( pEnemy );
      }

      if( !pEnemy->hateListHasActor( player.getAsPlayer() ) )
        pEnemy->hateListAdd( player.getAsPlayer(), 1 );
    }

    const uint32_t m_giver;
    const uint32_t m_object;
    const uint32_t m_enemyLayout;
    const uint8_t m_nextSeq;
    const uint16_t m_searchScene;
  };
}
