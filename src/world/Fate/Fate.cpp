#include "Fate.h"

#include <algorithm>
#include <cmath>

#include <Actor/Player.h>
#include <Quest/Relic.h>
#include <AI/Controller/Controller.h>
#include <Territory/Territory.h>
#include <Navi/NaviProvider.h>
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
  namespace
  {
    uint32_t groupHpPercent( size_t contributors )
    {
      if( contributors <= 4 )
      {
        return 100;
      }
      if( contributors < 16 )
      {
        return static_cast< uint32_t >( std::sqrt( 2500 * contributors ) );
      }
      return 25 * std::min< size_t >( contributors, 40 ) / 2;
    }

    uint32_t bossHpPercent( size_t contributors )
    {
      // Use the solo tier without a previous clear and stop at the highest observed tier.
      const auto count = std::clamp< size_t >( contributors, 1, 80 );
      return count <= 4 ? 4 + 24 * count : 100 + 25 * ( count - 4 ) / 2;
    }
  }// namespace

  Encounter::EncounterDefinition Fate::definitionForRun() const
  {
    // All waves use the same HP. Keep the original template for the next run.
    auto run = definition;
    for( auto& actor : run.participants )
    {
      if( !actor.scaleHp )
      {
        continue;
      }

      const auto percent = actor.layoutId == config().trackHpLayout ? bossHpPercent( previousContributors )
                                                                    : groupHpPercent( previousContributors );
      // Round down to whole percent before applying it to the base HP.
      const auto hp = static_cast< uint64_t >( actor.hp ) * percent / 100;
      actor.hp = static_cast< uint32_t >( std::clamp< uint64_t >( hp, 1, UINT32_MAX ) );
    }
    return run;
  }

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
    if( config().escortPathId && status == Common::FateStatus::Active && isOpen( time ) )
    {
      // The first kill opens the server path. Reserve the final point for a live
      // arrival, whether the kills happen before or after the escort arrives.
      auto escort = pEncounter->getBNpc( config().startLayout );
      if( !escort || !escort->isAlive() )
      {
        failed = true;
        return;
      }
      if( !completed )
      {
        escort->setFlag( Entity::NoRoam );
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
      {
        escort->removeFlag( Entity::NoRoam );
        auto nav = pEncounter->getTeriPtr()->getNaviProvider();
        controller->followServerPath( config().escortPathId, nav ? Controller::IgnoreActorCollision : Controller::IgnoreNavmesh );
        if( !path.m_active || path.m_serverPathId != config().escortPathId )
        {
          failed = true;
          return;
        }
        escortWaypoint = 0;
        escortDeadline = time + 20000;
        // A server path can continue into a later leg beyond this FATE.
        // Keep only the contiguous part inside the objective's bounds.
        auto end = std::find_if( path.m_points.begin(), path.m_points.end(), [ & ]( const auto& point ) {
          const auto& center = definition.position;
          const auto& bounds = definition.position2;
          return std::abs( point.y - center.y ) > bounds.y ||
                 std::hypot( point.x - center.x, point.z - center.z ) > bounds.x;
        } );
        path.m_points.erase( end, path.m_points.end() );
      }
      if( path.m_type != Controller::PathType::ServerPath || path.m_serverPathId != config().escortPathId ||
          path.m_points.empty() )
      {
        failed = true;
        return;
      }
      if( !path.m_active )
      {
        if( path.m_currPointIndex != path.m_points.size() ||
            Common::Util::distance( escort->getPos(), path.m_points.back() ) > 4.f )
        {
          failed = true;
          return;
        }
        escort->setFlag( Entity::NoRoam );
        if( completed == config().goal - 1 )
          advance( 1, time );
        return;
      }
      // A long route can be progressing normally after twenty seconds.
      if( path.m_currPointIndex != escortWaypoint )
      {
        escortWaypoint = path.m_currPointIndex;
        escortDeadline = time + 20000;
      }
      if( time >= escortDeadline && path.m_flags == Controller::IgnoreActorCollision )
      {
        // A missing connection in the mesh must not strand the escort.
        // Finish the remaining points using the same direct path as meshless zones.
        if( auto nav = pEncounter->getTeriPtr()->getNaviProvider(); nav && escort->getAgentId() != -1 )
          nav->resetMoveTarget( escort->getAgentId() );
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
      const auto remaining = config().goal - completed - ( config().escortPathId ? 1u : 0u );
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
