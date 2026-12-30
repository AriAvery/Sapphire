// The PC layout lacks server spawn records. See the duty 25 reconstruction notes in docs/duties.md.
#include "Encounter.h"
#include "Action/Action.h"
#include "Action/ActionResultBuilder.h"
#include "Actor/BNpc.h"
#include "Actor/Player.h"
#include "Manager/ActionMgr.h"
#include "Network/Util/PacketUtil.h"
#include "Random/RNGMgr.h"
#include "StatusEffect/StatusEffect.h"
#include "Territory/InstanceContent.h"
#include "Util/UtilMath.h"
#include "xiv_offline/OfflineParty.h"

#include <algorithm>

namespace Sapphire::World::Encounter
{
  namespace
  {
    using Point = Common::Vector3;
    using Common::Util::distance;

    void buff( const Entity::BNpcPtr& boss, unsigned id, unsigned ms, int power = 0 )
    {
      boss->removeSingleStatusEffectById( id );
      auto effect = StatusEffect::make_StatusEffect( id, boss, boss, ms, 3000 );
      effect->setFlag( static_cast< uint32_t >( Common::StatusEffectFlag::BuffCategory ) |
                       static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath ) );
      if( power )
        effect->setModifier( Common::ParamModifier::DamageDealtPercent, power );
      boss->addStatusEffect( effect );
    }

    void animate( const Entity::BNpcPtr& source, unsigned action, const Entity::CharaPtr& target, InstanceContent& instance )
    {
      Action::ActionResultBuilder effect( source, action, 1.f, instance.getNextActionResultId(), 0 );
      effect.setMainTarget( target->getId() );
      effect.sendActionResults( { target } );
    }
  }

  struct Encounter::VigilHard
  {
    uint64_t now{}, nextCast{}, nextAdds{}, hasteUntil{};
    unsigned attack{};
    std::optional< Point > beforeSwinge;
    bool heirs[2]{};

    uint64_t reload[4]{}, stun[4]{}, shieldAt{}, shieldEnd{}, pulseAt{}, knightAt{};
    unsigned pulses{}, corner{}, wave{};
    Action::ActionPtr shell, stomp, lastStand;
    bool opening{};
    uint64_t nextHit{};
    struct Dragon
    {
      uint64_t ready{};
      Action::ActionPtr charge;
      std::weak_ptr< Entity::Player > pursuit;
      unsigned previous{};
    } dragons[2];
    bool joined{}, roar{};
  };

  bool Encounter::fireBertha( unsigned index, Entity::Player& gunner )
  {
    auto state = m_vigilHard;
    auto boss = getBNpc( 9250002 );
    auto gun = getBNpc( 9250030 + index );
    if( !state || index >= 4 || m_status != EncounterStatus::ACTIVE || !boss || !boss->isAlive() ||
        !gun || !gunner.isAlive() || gunner.getTerritoryId() != gun->getTerritoryId() ||
        distance( gunner.getPos(), gun->getPos() ) > 7.f || state->reload[index] > state->now )
      return false;
    auto& instance = *m_pTeri->getAsInstanceContent();
    auto cast = boss->getCurrentAction();
    if( state->lastStand )
      return false;
    if( !boss->hasStatusEffect( 529 ) && cast && cast->getId() == 2299 && !cast->isInterrupted() && state->stun[index] <= state->now )
    {
      animate( gun, 2308, boss, instance );
      cast->interrupt();
      boss->setCurrentAction( nullptr );
      state->stun[index] = state->now + 30000;
    }
    else if( boss->hasStatusEffect( 529 ) )
    {
      animate( gun, 2309, boss, instance );
      animate( boss, 2304, gun, instance );
      gunner.takeDamage( 1800, true, boss->getId() );
    }
    else
    {
      auto target = boss;
      for( unsigned i = 0; i < 4; ++i )
        if( auto add = getBNpc( 9250020 + i ); add && add->isAlive() && distance( add->getPos(), gun->getPos() ) >= 6.f &&
            ( add->getId() == gunner.getTargetId() || OfflineParty::isCompanion( gunner.getId() ) ) )
        {
          target = add;
          break;
        }
      if( distance( target->getPos(), gun->getPos() ) < 6.f )
        return false;
      animate( gun, 2307, target, instance );
      for( unsigned i = 0; i < 4; ++i )
        if( auto add = getBNpc( 9250020 + i ); add && add->isAlive() && distance( add->getPos(), target->getPos() ) <= 5.f )
          add->takeDamage( 3000, true, gunner.getId() );
      if( distance( boss->getPos(), target->getPos() ) <= 5.f )
        boss->takeDamage( 3000, true, gunner.getId() );
    }
    state->reload[index] = state->now + 3500;
    return true;
  }

  void Encounter::updateVigilHard( uint64_t now )
  {
    if( !m_vigilHard )
      m_vigilHard = std::make_shared< VigilHard >();
    auto& state = *m_vigilHard;
    if( now < state.now + 100 )
      return;
    state.now = now;
    const auto elapsed = now - m_startTime;
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
    auto& instance = *m_pTeri->getAsInstanceContent();
    std::set< Entity::GameObjectPtr > actors;
    for( const auto& [ id, owner ] : m_pTeri->getPlayers() )
    {
      actors.insert( owner );
      OfflineParty::addActionTargets( *owner, actors, false, false );
    }
    std::vector< Entity::PlayerPtr > players;
    for( const auto& actor : actors )
      if( auto player = actor->getAsPlayer(); player && player->isAlive() && isPositionInside( player->getPos() ) )
        players.push_back( player );
    if( players.empty() )
      return;
    auto randomTarget = [&] { return players[rng.getRandGenerator< size_t >( 0, players.size() - 1 ).next()]; };
    auto announce = [&]( const std::string& msg ) {
      for( const auto& [ id, player ] : m_pTeri->getPlayers() )
        Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage, msg );
    };

    if( auto boss = getBNpc( 9250003 ); boss && boss->isAlive() )
    {
      if( elapsed >= 25800 && now >= state.nextAdds )
      {
        auto target = randomTarget();
        for( const auto& player : players )
        {
          using Job = Common::ClassJob;
          auto job = player->getClass();
          if( job == Job::Whitemage || job == Job::Conjurer || job == Job::Scholar || job == Job::Astrologian )
            target = player;
        }
        for( unsigned i = 0; i < 2; ++i )
          if( auto heir = spawnParticipant( 9250010 + i, 0, 0, 0, nullptr, 0.f, target ) )
            state.heirs[i] = true;
        state.nextAdds = now + 45000;
        announce( "Vigil heirs pursue " + target->getName() + "! Keep them away from Gorynich." );
      }
      for( unsigned i = 0; i < 2; ++i )
      {
        auto heir = getBNpc( 9250010 + i );
        if( !state.heirs[i] || !heir || heir->isAlive() )
          continue;
        state.heirs[i] = false;
        auto hit = [&]( const Entity::CharaPtr& victim ) {
          return distance( heir->getPos(), victim->getPos() ) <= ( i ? 15.f : 20.f ) &&
                 ( i || heir->isFacingTarget( *victim, 0.5f ) );
        };
        animate( heir, i ? 2297 : 2296, heir, instance );
        for( const auto& player : players )
          if( hit( player ) )
            player->takeDamage( 480, true, heir->getId() );
        if( hit( boss ) )
        {
          buff( boss, 443, 20000, 25 );
          buff( boss, 8, 20000 );
          state.hasteUntil = now + 20000;
        }
      }
      // CAXaD7wkWfjbM2JB #43 includes 101.54s of trash before first boss contact.
      constexpr unsigned pattern[] = { 2295, 2293, 2295, 2294, 2293 };
      if( !state.nextCast )
        state.nextCast = m_startTime + 8600;
      auto id = pattern[state.attack % 5];
      // Back up to the edge of the room before aiming Swinge across it.
      if( id == 2295 && now + 2100 >= state.nextCast && !boss->getCurrentAction() )
      {
        if( !state.beforeSwinge )
          state.beforeSwinge = boss->getPos();
        boss->setFlag( Entity::Immobile );
        auto wall = getPos() + Point{ state.attack % 5 == 0 ? -10.f : 10.f, 0.f, 0.f };
        auto path = wall - boss->getPos();
        auto length = distance( wall, boss->getPos() );
        if( length > 0.3f )
        {
          boss->face( wall );
          boss->setPos( boss->getPos() + path * std::min( 1.f, 1.f / length ), false );
          boss->sendPositionUpdate( now );
        }
      }
      else if( !boss->getCurrentAction() && state.beforeSwinge )
      {
        // Return to the melee position after the cone. The wall is outside
        // normal pursuit navigation and would strand the next Rake.
        auto path = *state.beforeSwinge - boss->getPos();
        auto length = distance( *state.beforeSwinge, boss->getPos() );
        if( length > 0.3f )
        {
          boss->face( *state.beforeSwinge );
          boss->setPos( boss->getPos() + path * std::min( 1.f, 1.f / length ), false );
          boss->sendPositionUpdate( now );
        }
        else
        {
          boss->removeFlag( Entity::Immobile );
          state.beforeSwinge.reset();
        }
      }
      if( now >= state.nextCast && !boss->getCurrentAction() )
      {
        auto target = boss->hateListGetHighest();
        if( id == 2295 || !target )
          target = randomTarget();
        boss->face( target->getPos() );
        if( actions.handleTargetedAction( *boss, id, id == 2293 ? target->getId() : boss->getId(), 0, id == 2293 ? 185 : 150 ) )
        {
          ++state.attack;
          state.nextCast = now + ( now < state.hasteUntil ? 8200 : 10300 );
        }
      }
      return;
    }

    if( auto boss = getBNpc( 9250002 ); boss && boss->isAlive() )
    {
      // Friendly NPC damage is independent of the player's level and gear.
      // Use the medians of the six pulls, once per resolved attack.
      auto hitKnights = [&]( unsigned damage, float radius, bool single ) {
        for( unsigned i = 0; i < 4; ++i )
          if( auto knight = getBNpc( 9250040 + i ); knight && knight->isAlive() &&
              distance( boss->getPos(), knight->getPos() ) <= radius )
          {
            knight->takeDamage( damage, true, boss->getId() );
            if( single )
              break;
          }
      };
      if( !state.opening )
      {
        state.opening = true;
        actions.handleTargetedAction( *boss, 2336, boss->getId(), 0, 80 );
        hitKnights( 497, 50.f, false );
        state.knightAt = m_startTime + 7200;
        state.nextHit = m_startTime + 7000;
      }
      if( state.stomp && state.stomp != boss->getCurrentAction() )
      {
        if( !state.stomp->isInterrupted() )
          hitKnights( 2730, 40.f, false );
        state.stomp.reset();
      }
      bool defended = false;
      for( unsigned i = 0; i < 4; ++i )
        if( auto knight = getBNpc( 9250040 + i ); knight && knight->isAlive() )
          defended = true;
      if( !defended )
      {
        if( state.lastStand && state.lastStand != boss->getCurrentAction() )
        {
          setStatus( EncounterStatus::FAIL );
          return;
        }
        if( !boss->getCurrentAction() && actions.handleTargetedAction( *boss, 2299, boss->getId(), 0, 9999 ) )
        {
          announce( "The knights have fallen! Hard Stomp can no longer be interrupted." );
          state.lastStand = boss->getCurrentAction();
        }
        return;
      }
      if( now >= state.nextHit && !state.pulses && !boss->getCurrentAction() && !state.shieldEnd )
      {
        hitKnights( 972, 8.f, true );
        state.nextHit = now + 3000;
      }

      // The first short spin is followed by a seven-pulse traverse and a 71s loop.
      struct Step { unsigned at, action; };
      constexpr Step sequence[] = { { 18200, 2299 }, { 30300, 2300 }, { 52100, 2302 },
                                    { 72200, 2299 }, { 93500, 2302 }, { 112500, 2299 },
                                    { 124700, 2300 }, { 134400, 2299 }, { 164500, 2302 } };
      if( !state.nextCast )
      {
        state.nextCast = m_startTime + sequence[0].at;
        announce( "Use Bertha to fire Iron Kiss. Fire during Hard Stomp to stun. Hold fire during Diamondback!" );
      }
      if( state.shell && state.shell != boss->getCurrentAction() )
      {
        if( !state.shell->isInterrupted() )
          state.shieldAt = now + 800;
        state.shell.reset();
      }
      if( state.shieldAt && now >= state.shieldAt )
      {
        state.shieldAt = 0;
        state.shieldEnd = now + 6000;
        buff( boss, 529, 6000 );
        boss->setInvincibilityType( Common::InvincibilityIgnoreDamage );
        announce( "Diamondback reflects cannon fire!" );
      }
      if( state.shieldEnd && now >= state.shieldEnd )
      {
        state.shieldEnd = 0;
        boss->removeSingleStatusEffectById( 529 );
        boss->setInvincibilityType( Common::InvincibilityNone );
      }
      if( now >= state.nextCast && !boss->getCurrentAction() )
      {
        auto step = sequence[state.attack];
        if( step.action == 2302 )
        {
          state.pulses = state.attack == 2 ? 3 : 7;
          state.pulseAt = now;
          state.corner = rng.getRandGenerator< unsigned >( 0, 3 ).next();
        }
        else
        {
          if( !actions.handleTargetedAction( *boss, step.action, boss->getId(), 0, step.action == 2299 ? 420 : 0 ) )
            return;
          if( step.action == 2299 )
            state.stomp = boss->getCurrentAction();
          if( step.action == 2300 )
            state.shell = boss->getCurrentAction();
        }
        if( ++state.attack == 9 )
        {
          state.attack = 5;
          state.nextCast += 19000;
        }
        else
          state.nextCast += sequence[state.attack].at - step.at;
      }
      if( state.pulses && now >= state.pulseAt )
      {
        if( auto gun = getBNpc( 9250030 + state.corner ) )
        {
          auto path = gun->getPos() - boss->getPos();
          boss->setPos( boss->getPos() + path * ( 1.f / state.pulses ), false );
          boss->sendPositionUpdate( now );
          actions.handleTargetedAction( *boss, 2302, boss->getId(), 0, 165 );
          hitKnights( 2435, 8.f, false );
        }
        state.pulseAt += 1380;
        --state.pulses;
      }
      if( !state.pulses && !boss->getCurrentAction() && distance( boss->getPos(), getPos() ) > 1.f )
      {
        auto path = getPos() - boss->getPos();
        boss->setPos( boss->getPos() + path * ( 0.7f / distance( boss->getPos(), getPos() ) ), false );
        boss->sendPositionUpdate( now );
      }
      if( elapsed >= 54000 + state.wave * 42000 )
      {
        unsigned offset = state.wave++ % 2 * 2;
        for( unsigned i = 0; i < 2; ++i )
          spawnParticipant( 9250020 + offset + i, 0, 0, 0, nullptr, 0.f, randomTarget() );
      }
      if( now >= state.knightAt )
      {
        state.knightAt = now + 3000;
        for( unsigned i = 0; i < 4; ++i )
          if( auto knight = getBNpc( 9250040 + i ); knight && knight->isAlive() &&
              distance( knight->getPos(), boss->getPos() ) <= 8.f && !state.shieldEnd )
          {
            animate( knight, i < 2 ? 717 : 722, boss, instance );
            animate( knight, i < 2 ? 870 : 871, boss, instance );
            boss->takeDamage( 17, true, knight->getId() );
          }
      }
      return;
    }

    if( m_definition.key != "Giruveganaus" )
      return;
    auto first = getBNpc( 9250001 );
    if( !state.joined && ( !first || !first->isAlive() || first->getHpPercent() <= 50 ) )
    {
      // A late joiner becomes required even when the original dies in a single hit.
      if( auto twin = spawnParticipant( 9250004, 0, 0, 0, nullptr, 0.f, randomTarget() ) )
      {
        m_bossBnpcs.emplace( twin->getId(), twin );
        state.joined = true;
        announce( "A second Giruveganaus joins the battle!" );
      }
    }
    for( unsigned i = 0; i < 2; ++i )
    {
      auto dragon = i ? getBNpc( 9250004 ) : first;
      if( !dragon || !dragon->isAlive() || dragon->getCurrentAction() )
        continue;
      auto& turn = state.dragons[i];
      // Keep charges and pursuit inside the last room, even if a dodge
      // takes the selected player through the exit.
      auto inside = [&]( Point p ) {
        auto length = distance( p, getPos() );
        return length <= 13.f ? p : getPos() + ( p - getPos() ) * ( 13.f / length );
      };
      if( turn.charge )
      {
        if( !turn.charge->isInterrupted() && isPositionInside( turn.charge->getPos() ) )
        {
          dragon->setPos( inside( turn.charge->getPos() ), false );
          dragon->sendPositionUpdate( now );
        }
        turn.charge.reset();
      }
      if( !turn.ready )
        turn.ready = i ? now + 1400 : m_startTime + 1100;
      if( now < turn.ready )
      {
        if( auto target = turn.pursuit.lock(); target && target->isAlive() )
        {
          auto goal = inside( target->getPos() );
          auto pos = dragon->getPos();
          auto length = distance( goal, pos );
          if( length > 3.f )
          {
            dragon->face( goal );
            dragon->setPos( pos + ( goal - pos ) * ( 0.55f / length ), false );
            dragon->sendPositionUpdate( now );
          }
        }
        continue;
      }

      // Choose a fresh direction and attack independently of tank enmity.
      auto target = randomTarget();
      constexpr unsigned choices[] = { 2310, 2313, 2314, 2311, 2312 };
      auto id = choices[rng.getRandGenerator< unsigned >( 0, state.joined ? 4 : 2 ).next()];
      if( !i && !state.roar )
        id = 2316;
      else if( i && !turn.previous )
        id = 2310;
      else if( id == turn.previous )
        id = id == 2310 ? 2313 : 2310;
      auto pos = dragon->getPos();
      if( id != 2313 )
        dragon->face( target->getPos() );
      else
        dragon->face( pos + ( pos - target->getPos() ) );
      auto aim = id == 2311 || id == 2314 ? target->getId() : dragon->getId();
      if( actions.handleTargetedAction( *dragon, id, aim, 0, id == 2316 ? 0 : 140 ) )
      {
        if( id == 2314 )
          turn.charge = dragon->getCurrentAction();
        turn.pursuit = randomTarget();
        state.roar = true;
        turn.previous = id;
        turn.ready = now + ( id == 2316 ? 2500 : 6100 );
      }
    }
  }
}
