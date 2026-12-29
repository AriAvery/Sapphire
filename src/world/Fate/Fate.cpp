#include "Fate.h"

#include <algorithm>
#include <cmath>

#include <Actor/Player.h>
#include <Quest/Relic.h>
#include <AI/Controller/Controller.h>
#include <Territory/Territory.h>
#include <Manager/MgrUtil.h>
#include <Manager/PlayerMgr.h>
#include <Network/Util/FatePacket.h>
#include <Service.h>
#include <WorldServer.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include <xiv_offline/OfflineRules.h>

using namespace Sapphire;
using namespace Sapphire::Network::Util::Packet;

namespace Sapphire::World
{
  bool Fate::inRange( const Entity::Player& player ) const
  {
    const auto& pos = player.getPos();
    const auto& center = definition.position;
    const auto& bounds = definition.position2;
    return std::abs( pos.y - center.y ) <= bounds.y && std::hypot( pos.x - center.x, pos.z - center.z ) <= bounds.x;
  }

  bool Fate::overlaps( const Fate& other ) const
  {
    const auto& center = definition.position;
    const auto& pos = other.definition.position;
    return std::abs( pos.y - center.y ) <= definition.position2.y + other.definition.position2.y &&
           std::hypot( pos.x - center.x, pos.z - center.z ) <= definition.position2.x + other.definition.position2.x;
  }

  bool Fate::isInitialized( uint32_t playerId ) const
  {
    const auto it = participants.find( playerId );
    return it != participants.end() && it->second.initialized;
  }

  bool Fate::hasExpired( uint64_t time ) const
  {
    const auto deadline = deliveryDeadline ? deliveryDeadline : started + config().duration * 1000ULL;
    return time >= deadline;
  }

  bool Fate::isOpen( uint64_t time ) const
  {
    return pEncounter && !failed && !finished && !hasExpired( time ) &&
           ( completed < config().goal || deliveryDeadline );
  }

  bool Fate::canInteract( const Entity::Player& player, uint64_t time ) const
  {
    if( !isOpen( time ) || !isInitialized( player.getId() ) || !player.isAlive() || !inRange( player ) )
      return false;

    // Overlevelled players can accept an introduction before opting into level sync.
    return player.getFateId() == config().id || ( !player.getFateId() && status == Common::FateStatus::Preparing );
  }

  Entity::BNpcPtr Fate::getStarter( const Entity::Player& player ) const
  {
    if( !pEncounter || !config().startLayout )
      return nullptr;
    auto pNpc = pEncounter->getBNpc( config().startLayout );
    if( !pNpc || !pNpc->isAlive() || Common::Util::distance( player.getPos(), pNpc->getPos() ) > InteractionRange )
      return nullptr;
    return pNpc;
  }

  void Fate::updateObjective( uint64_t time )
  {
    if( deliveryDeadline )
      return;
    pEncounter->update( time );
    if( const auto& dest = config().escortDestination; dest && status == Common::FateStatus::Active && isOpen( time ) )
    {
      // The first kill opens a path. Reserve the last point for a live arrival,
      // even when the party clears the entire ambush before the escort moves.
      auto escort = pEncounter->getBNpc( config().startLayout );
      if( !escort || !escort->isAlive() )
      {
        failed = true;
        return;
      }
      if( !completed )
        return;
      if( Common::Util::distance( escort->getPos(), *dest ) <= 4.f )
      {
        escort->setFlag( Entity::NoRoam );
        if( completed == config().goal - 1 )
          advance( 1, time );
        return;
      }
      auto controller = escort->getController();
      if( !controller )
      {
        failed = true;
        return;
      }
      using Controller = AI::Controller::Controller;
      auto& path = controller->getPath();
      if( !escortDeadline )
        escortDeadline = time + 20000;
      if( !path.m_active )
      {
        escort->removeFlag( Entity::NoRoam );
        const bool nav = time < escortDeadline && pEncounter->getTeriPtr()->getNaviProvider() && escort->getAgentId() != -1;
        controller->pathTo( *dest, 1.f, nav ? Controller::IgnoreActorCollision : Controller::IgnoreNavmesh );
        if( !path.m_active )
          failed = true;
      }
      else if( time >= escortDeadline && path.m_flags == Controller::IgnoreActorCollision )
      {
        // A missing connection in the mesh must not strand the escort.
        // Finish the short approach using the same direct path as meshless zones.
        path.m_flags = Controller::IgnoreNavmesh;
      }
      return;
    }
    if( !config().trackHpLayout )
      return;

    auto pBoss = pEncounter->getBNpc( config().trackHpLayout );
    if( pBoss && pBoss->isAlive() && !completed )
      setProgress( static_cast< uint8_t >( 100 - std::clamp( pBoss->getHpPercent(), 1u, 100u ) ) );
  }

  void Fate::advance( uint32_t amount, uint64_t time )
  {
    if( completed >= config().goal )
      return;

    completed += std::min( amount, config().goal - completed );
    if( completed == config().goal && config().collection )
    {
      deliveryDeadline = time + config().collection->graceSeconds * 1000ULL;
      startEpoch = Common::Util::getTimeSeconds();
    }
    setProgress( static_cast< uint8_t >( 100ULL * completed / config().goal ) );
  }

  void Fate::setProgress( uint8_t percent )
  {
    if( progress == percent )
      return;

    progress = percent;
    for( const auto& [ id, pPlayer ] : pEncounter->getTeriPtr()->getPlayers() )
    {
      if( !isInitialized( id ) )
        continue;
      if( deliveryDeadline )
      {
        sendFateTransition( *pPlayer, *this );
      }
      sendFateProgress( *pPlayer, config().id, progress );
    }
  }

  void Fate::onDeath( Entity::BNpc& npc, uint64_t time )
  {
    // Entity IDs identify individual spawns even when several share a layout.
    if( !isOpen( time ) || deliveryDeadline || !defeated.insert( npc.getId() ).second )
      return;

    using Outcome = Encounter::FateDefeat::Type;
    const auto effect = pEncounter->onParticipantDefeated( npc );
    if( effect.type == Outcome::Fail )
    {
      failed = true;
      return;
    }
    if( status != Common::FateStatus::Active || effect.type == Outcome::None )
      return;

    if( effect.type == Outcome::Advance )
    {
      const auto remaining = config().goal - completed - ( config().escortDestination ? 1u : 0u );
      advance( std::min( effect.amount, remaining ), time );
    }

    const auto targets = npc.getHateList();
    for( const auto& [ id, pPlayer ] : pEncounter->getTeriPtr()->getPlayers() )
    {
      if( !isInitialized( id ) || pPlayer->getFateId() != config().id || !inRange( *pPlayer ) )
        continue;
      const bool contributed = std::any_of( targets.begin(), targets.end(), [ & ]( const auto& pTarget ) {
        auto pMember = pTarget->getAsPlayer();
        return pMember && pMember->getFateId() == config().id &&
               ( pMember == pPlayer || ( pPlayer->getPartyId() && pMember->getPartyId() == pPlayer->getPartyId() ) );
      } );
      if( !contributed )
        continue;
      if( effect.type == Outcome::GrantItem )
        receiveItem( *pPlayer, effect.amount );
      else
        participants.at( id ).credit += effect.amount;
    }
  }

  void Fate::reward( Entity::Player& player, uint64_t credit ) const
  {
    if( !credit )
      return;

    // The client indexes its results as gold, silver and bronze, starting at zero.
    const uint8_t rank = credit * 2 >= config().goal ? 0 : credit * 4 >= config().goal ? 1
                                                                                       : 2;
    const auto& rules = OfflineRules::get();
    const auto scale = [ rank ]( uint32_t amount, uint32_t rate ) {
      constexpr uint32_t percentages[] = { 100, 60, 30 };
      return OfflineRules::scale( OfflineRules::scale( amount, percentages[ rank ] ), rate );
    };
    const auto exp = scale( config().exp, rules.fateExp );
    const auto gained = Manager::playerMgr().onGainExp( player, exp, Manager::PlayerMgr::ExpSource::Fate );
    auto award = [ & ]( Common::CurrencyType type, uint32_t amount ) -> uint32_t {
      if( !amount )
        return 0;
      return player.addEarnedCurrency( type, amount );
    };
    const auto gil = award( Common::CurrencyType::Gil, scale( config().gil, rules.fateGil ) );
    uint32_t seals = 0;
    constexpr Common::CurrencyType currencies[] = { Common::CurrencyType::StormSeal, Common::CurrencyType::SerpentSeal, Common::CurrencyType::FlameSeal };
    const auto gc = player.getGc();
    if( gc && gc <= std::size( currencies ) )
      seals = award( currencies[ gc - 1 ], scale( config().seals, rules.fateSeals ) );
    sendFateReward( player, config().id, rank, gained, gil, seals );
    if( player.getCharacterId() && player.isQuestCompleted( 66971 ) )
    {
      auto main = player.getEquippedWeapon();
      const auto* w = Relic::current( player );
      if( w && main && main->getId() == w->stages[ 1 ] )
      {
        if( auto item = Relic::atma( player.getTerritoryTypeId() ) )
          player.addItem( item );
      }
      else if( w && main && player.isQuestCompleted( 67000 ) )
      {
        for( unsigned stage = 3; stage <= 7; ++stage )
          if( main->getId() == w->stages[ stage ] )
            player.addItem( 7883 );
      }
    }
    Common::Service< WorldServer >::ref().playerEvents().fateCredited.publish( { player, config().id } );
  }
}// namespace Sapphire::World
