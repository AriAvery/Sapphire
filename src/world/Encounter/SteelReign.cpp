#include "Encounter.h"
#include "Actor/BNpc.h"
#include "Actor/Player.h"
#include "StatusEffect/StatusEffect.h"
#include "Territory/Territory.h"
#include "Action/Action.h"
#include "Action/ActionResultBuilder.h"
#include "Manager/ActionMgr.h"
#include "Service.h"
#include "Util/UtilMath.h"
#include <Random/RNGMgr.h>
#include "xiv_offline/OfflineParty.h"

#include <algorithm>
#include <cstdint>
#include <set>
#include <vector>

namespace Sapphire::World::Encounter
{
  namespace
  {
    // A FATE may contain virtual party members that have no territory cell.
    std::vector< Entity::PlayerPtr > odinPlayers( Sapphire::Territory& zone, const Encounter& fight,
                                                   uint16_t fateId )
    {
      std::set< Entity::GameObjectPtr > actors;
      for( const auto& [ id, owner ] : zone.getPlayers() )
      {
        actors.insert( owner );
        OfflineParty::addActionTargets( *owner, actors, false, false );
      }
      std::vector< Entity::PlayerPtr > result;
      for( const auto& actor : actors )
        if( auto player = actor->getAsPlayer();
            player && player->isAlive() && player->getFateId() == fateId &&
            fight.isPositionInside( player->getPos() ) )
          result.push_back( player );
      std::sort( result.begin(), result.end(), []( const auto& a, const auto& b ) { return a->getId() < b->getId(); } );
      return result;
    }

    void spearEffect( const Entity::BNpcPtr& spear, const Entity::PlayerPtr& target, bool bind )
    {
      const auto id = bind ? 13 : 352;
      if( target->hasStatusEffect( id ) )
        return;
      auto effect = StatusEffect::make_StatusEffect( id, spear, target, bind ? 30000 : 4000, 3000 );
      uint32_t flags = static_cast< uint32_t >( Common::StatusEffectFlag::DebuffCategory ) |
                       static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath );
      if( bind )
        flags |= static_cast< uint32_t >( Common::StatusEffectFlag::LockMovement ) |
                 static_cast< uint32_t >( Common::StatusEffectFlag::CanDispel );
      else
        effect->setModifier( Common::ParamModifier::TickDamage, 50 );
      effect->setFlag( flags );
      target->addStatusEffect( effect );
    }

    void releaseSpear( const Entity::BNpcPtr& spear, const Entity::PlayerPtr& player )
    {
      for( auto id : { 13, 352 } )
        player->removeSingleStatusEffectById( id, spear->getId() );
    }
  }

  void Encounter::armGungnir( Entity::BNpc& odin, uint64_t time )
  {
    auto& wave = m_gungnir;
    // Preserve the in-flight cast and its landing snapshot until impact resolves.
    if( wave.cast )
      return;
    auto targets = odinPlayers( *m_pTeri, *this, m_definition.fate.id );
    auto rng = Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine();
    std::shuffle( targets.begin(), targets.end(), *rng );
    wave.cast = odin.getCurrentAction();
    wave.landings.clear();
    // 778 casts for two seconds. Hopelessness hits four seconds after the throw.
    wave.impactAt = time + 6000;
    std::set< uint32_t > selected;
    for( const auto& player : targets )
    {
      if( !selected.insert( player->getId() ).second )
        continue;
      // Stacked players still occupy distinct landing slots at their shared position.
      wave.landings.push_back( player->getPos() );
      if( wave.landings.size() >= ( wave.triple ? 3u : 1u ) )
        break;
    }
  }

  void Encounter::clearGungnir()
  {
    for( const auto& spear : m_gungnir.spears )
    {
      for( const auto& [ id, weak ] : spear.victims )
        if( auto player = weak.lock() )
          releaseSpear( spear.actor, player );
      if( m_pTeri->getActiveBNpcByEntityId( spear.actor->getId() ) == spear.actor )
        m_pTeri->removeActor( spear.actor );
    }
    m_gungnir = {};
  }

  void Encounter::updateGungnir( uint64_t time )
  {
    auto& wave = m_gungnir;
    if( ( !wave.cast && wave.spears.empty() ) || time < wave.nextTick )
      return;
    wave.nextTick = time + 250;
    auto odin = getBNpc( m_definition.fate.trackHpLayout );
    if( !odin || !odin->isAlive() || odin->getState() != Entity::BNpcState::Combat )
    {
      clearGungnir();
      return;
    }

    auto players = odinPlayers( *m_pTeri, *this, m_definition.fate.id );
    if( wave.cast && time >= wave.impactAt && odin->getCurrentAction() != wave.cast )
    {
      if( !wave.cast->isInterrupted() )
      {
        EncounterBNpc proto{};
        // Borrow only the spawn template. Layout zero keeps spears out of the victory objective.
        proto.layoutId = odin->getLayoutId();
        proto.type = Common::BNpcType::Enemy;
        proto.baseId = 1631;
        proto.nameId = 1858;
        proto.hp = 500;
        for( const auto& pos : wave.landings )
        {
          auto spear = m_pTeri->createEncounterBNpc( proto, 0, odin->getLevel(), pos );
          if( !spear )
            continue;
          spear->setFateId( m_definition.fate.id );
          // init() derives normal mob HP from level. The spear has its own HP
          // and belongs to the public FATE, without a personal trigger owner.
          spear->setEncounterHp( proto.hp );
          spear->resetFlags( Entity::Immobile | Entity::NoRoam | Entity::AutoAttackDisabled );
          m_pTeri->pushActor( spear );
          auto& state = wave.spears.emplace_back( Gungnir::Spear{ spear, time + 2100, {} } );
          Common::Service< Manager::ActionMgr >::ref().handleTargetedAction( *spear, 786, spear->getId(), 0, 105 );
          for( const auto& player : players )
            if( Common::Util::distance( spear->getPos(), player->getPos() ) <= 20.f )
            {
              state.victims[ player->getId() ] = player;
              spearEffect( spear, player, true );
            }
        }
      }
      wave.cast.reset();
      wave.landings.clear();
    }

    // Remove dead spears and stale victims first so overlapping fields can
    // immediately take over any bleed released by this tick's removals.
    for( auto it = wave.spears.begin(); it != wave.spears.end(); )
    {
      auto& spear = it->actor;
      const bool present = m_pTeri->getActiveBNpcByEntityId( spear->getId() ) == spear;
      const bool alive = present && spear->isAlive();
      for( auto victim = it->victims.begin(); victim != it->victims.end(); )
      {
        auto player = victim->second.lock();
        if( alive && player && std::find( players.begin(), players.end(), player ) != players.end() )
        {
          ++victim;
          continue;
        }
        if( player )
          releaseSpear( spear, player );
        victim = it->victims.erase( victim );
      }
      if( !alive )
      {
        if( present )
          m_pTeri->removeActor( spear );
        it = wave.spears.erase( it );
        continue;
      }
      ++it;
    }
    for( auto& state : wave.spears )
    {
      auto& spear = state.actor;
      if( time < state.fieldAt )
        continue;
      if( state.fieldAt )
      {
        Action::ActionResultBuilder field( spear, 1351, 0.f, m_pTeri->getNextActionResultId(), 0 );
        field.setMainTarget( spear->getId() );
        field.sendActionResults( { spear } );
        state.fieldAt = 0;
      }
      for( const auto& player : players )
        if( Common::Util::distance( spear->getPos(), player->getPos() ) <= 5.f )
        {
          state.victims[ player->getId() ] = player;
          // Refresh only the bleed; a cleansed Bind belongs to the spear's impact.
          spearEffect( spear, player, false );
        }
    }
  }
}
