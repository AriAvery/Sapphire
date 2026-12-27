#pragma once

#include "QuestEnemy.h"
#include <Actor/BNpc.h>
#include <Actor/Player.h>
#include <Manager/EventMgr.h>
#include <Manager/QuestMgr.h>
#include <Service.h>
#include <Manager/TerritoryMgr.h>
#include <ScriptObject.h>
#include <Territory/Territory.h>

namespace Sapphire::ScriptAPI
{
  // Most offers have a separate acceptance scene. Older scripts can combine
  // both in scene zero. Deliveries also require a confirmed trade before rewards.
  class FieldQuest : public QuestScript
  {
  public:
    enum class TurnIn
    {
      Talk,
      Trade
    };

    enum class Offer
    {
      Separate,
      Combined
    };

    FieldQuest( uint32_t questId, uint32_t giver, uint32_t recipient, uint16_t rewardScene,
                TurnIn turnIn = TurnIn::Talk, Offer offer = Offer::Separate,
                uint32_t acceptFlags = HIDE_HOTBAR, uint32_t rewardFlags = HIDE_HOTBAR ) :
      QuestScript( questId ),
      m_giver( giver ),
      m_recipient( recipient ),
      m_rewardScene( rewardScene ),
      m_turnIn( turnIn ),
      m_offer( offer ),
      m_acceptFlags( acceptFlags ),
      m_rewardFlags( rewardFlags )
    {
    }

    void onTalk( World::Quest& quest, Entity::Player& player, uint64_t actorId ) override
    {
      if( quest.getSeq() == Seq0 && actorId == m_giver )
        eventMgr().playQuestScene( player, getId(), 0, HIDE_HOTBAR, bindSceneReturn( &FieldQuest::onOffer ) );
      else if( quest.getSeq() == SeqFinish && actorId == m_recipient )
      {
        if( m_turnIn == TurnIn::Trade )
          eventMgr().playQuestScene( player, getId(), m_rewardScene - 1, HIDE_HOTBAR, bindSceneReturn( &FieldQuest::onTrade ) );
        else
          showReward( player );
      }
    }

  protected:
    enum Sequence : uint8_t
    {
      Seq0 = 0,
      Seq1 = 1,
      Seq2 = 2,
      Seq3 = 3,
      Seq4 = 4,
      SeqFinish = 255,
    };

    virtual void accept( World::Quest& quest )
    {
      quest.setSeq( Seq1 );
    }

    static bool confirmed( const Event::SceneResult& result )
    {
      return result.errorCode == Common::EVENT_SCENE_SUCCESS && result.numOfResults && result.getResult( 0 ) == 1;
    }

    virtual void reward( Entity::Player& player, uint32_t choice )
    {
      player.finishQuest( getId(), choice );
    }

    void search( Entity::Player& player, uint32_t action, uint16_t scene,
                 Event::EventHandler::QuestSceneReturnCallback callback, uint32_t flags = NONE )
    {
      eventMgr().eventActionStart( player, getId(), action,
        [ this, scene, callback, flags ]( Entity::Player& player, uint32_t eventId, uint64_t additional )
        {
          eventMgr().playQuestScene( player, eventId, scene, flags, callback );
        }, nullptr, 0 );
    }

    // The event records the live target's entity ID. Captures consume a weakened
    // enemy without awarding kill loot or credit for another player's spawn.
    bool captureEnemy( Entity::Player& player, uint32_t baseId, uint8_t maxHpPercent )
    {
      auto pEvent = player.getEvent( getId() );
      auto pZone = teriMgr().getTerritoryByGuId( player.getTerritoryId() );
      if( !pEvent || !pZone )
        return false;

      auto pEnemy = pZone->getActiveBNpcByEntityId( static_cast< uint32_t >( pEvent->getActorId() ) );
      if( !pEnemy || !pEnemy->isAlive() || pEnemy->getBNpcBaseId() != baseId ||
          ( pEnemy->getTriggerOwnerId() && pEnemy->getTriggerOwnerId() != player.getId() ) ||
          !pEnemy->getMaxHp() || 100ULL * pEnemy->getHp() > static_cast< uint64_t >( maxHpPercent ) * pEnemy->getMaxHp() ||
          !pEnemy->hateListHasActor( player.getAsPlayer() ) )
        return false;

      pEnemy->hateListClear();
      pEnemy->setHp( 0 );
      pZone->removeActor( pEnemy );
      return true;
    }

    void spawnEnemy( Entity::Player& player, uint32_t layoutId, bool requiresItem = false, uint32_t trigger = 0, bool weaken = false )
    {
      auto pZone = teriMgr().getTerritoryByGuId( player.getTerritoryId() );
      if( !pZone )
        return;

      auto pEnemy = pZone->getActiveBNpcByLayoutIdAndTriggerOwner( layoutId, player.getId() );
      if( !pEnemy )
      {
        pEnemy = makeQuestEnemy( *pZone, player, getId(), layoutId, trigger );
        if( !pEnemy )
          return;
        pZone->pushActor( pEnemy );
        if( requiresItem )
          pEnemy->setInvincibilityType( weaken ? Common::InvincibilityStayAlive : Common::InvincibilityIgnoreDamage );
        Common::Service< World::Manager::QuestMgr >::ref().trackEnemy( getId(), pEnemy );
      }
      if( pEnemy && !pEnemy->hateListHasActor( player.getAsPlayer() ) )
        pEnemy->hateListAdd( player.getAsPlayer(), 1 );
    }

  private:
    void onOffer( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
    {
      if( quest.getSeq() != Seq0 || !confirmed( result ) )
        return;

      if( m_offer == Offer::Combined )
        accept( quest );
      else
        eventMgr().playQuestScene( player, getId(), 1, m_acceptFlags, bindSceneReturn( &FieldQuest::onAccept ) );
    }

    void onAccept( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
    {
      if( quest.getSeq() == Seq0 && result.errorCode == Common::EVENT_SCENE_SUCCESS )
        accept( quest );
    }

    void onTrade( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
    {
      if( quest.getSeq() == SeqFinish && confirmed( result ) )
        showReward( player );
    }

    void showReward( Entity::Player& player )
    {
      eventMgr().playQuestScene( player, getId(), m_rewardScene, m_rewardFlags, bindSceneReturn( &FieldQuest::onReward ) );
    }

    void onReward( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
    {
      if( quest.getSeq() == SeqFinish && confirmed( result ) )
        reward( player, result.getResult( 1 ) );
    }

    const uint32_t m_giver;
    const uint32_t m_recipient;
    const uint16_t m_rewardScene;
    const TurnIn m_turnIn;
    const Offer m_offer;
    const uint32_t m_acceptFlags;
    const uint32_t m_rewardFlags;
  };
}
