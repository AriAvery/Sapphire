#include "Encounter.h"
#include "Action/Action.h"
#include "Action/ActionLut.h"
#include "Actor/BNpc.h"
#include "Actor/Player.h"
#include "Manager/ActionMgr.h"
#include "StatusEffect/StatusEffect.h"
#include "Territory/InstanceContent.h"
#include "Util/UtilMath.h"
#include "xiv_offline/OfflineParty.h"

#include <algorithm>
#include <array>

namespace Sapphire::World::Encounter
{
  namespace
  {
    using Flag = Common::StatusEffectFlag;
    using Common::Util::distance;
    constexpr uint32_t debuff = static_cast< uint32_t >( Flag::DebuffCategory ) |
                                static_cast< uint32_t >( Flag::RemoveOnDeath );
    constexpr uint32_t immobilize = static_cast< uint32_t >( Flag::LockMovement ) |
                                    static_cast< uint32_t >( Flag::LockActions );

    // Apply area effects via the action's hit list. Players outside the splash
    // and players who dodge Ink Jet must not receive the status.
    Action::ActionEntry attack( uint16_t potency, uint16_t id, uint32_t duration )
    {
      Action::ActionEntry entry{};
      entry.potency = potency;
      entry.aggroModifier = 1.f;
      entry.targetFilter = Common::TargetFilter::All;
      auto& status = entry.statuses.target.emplace_back();
      status.id = id;
      status.duration = duration;
      status.statusRefreshPolicy = 0x11;
      status.flag = debuff | static_cast< uint32_t >( Flag::CanDispel );
      if( id == 569 )
        status.modifiers.push_back( { Common::ParamModifier::TickDamage, 50 } );
      else if( id == 571 )
        status.modifiers.push_back( { Common::ParamModifier::AccuracyPercent, -20 } );
      else if( id == 149 )
        status.flag = debuff | immobilize;
      return entry;
    }

    void mark( const Entity::BNpcPtr& source, const Entity::CharaPtr& target, uint16_t id, uint32_t duration )
    {
      auto status = StatusEffect::make_StatusEffect( id, source, target, duration, 3000 );
      status->setFlag( id == 570 ? static_cast< uint32_t >( Flag::BuffCategory ) :
                       debuff | ( id == 608 || id == 504 || id == 149 ? immobilize : 0 ) );
      target->addStatusEffect( status );
    }
  }

  struct Encounter::SastashaHard
  {
    unsigned cursor{}, volley{}, impale{}, wave{}, charge{}, shots{};
    uint64_t nextImpale{ 2900 }, nextBall{ 17000 }, claws{}, screw{}, instinct{};
    uint64_t nextHorn{ 4900 }, nextCharge{ 12900 }, keelhaul{}, aimAt{}, nextShot{}, plank{};
    uint64_t nextJet{ 9700 }, nextBlot{ 3700 }, tides{}, grabAt{};
    unsigned grip{}, grabStep{}, inkStep{};
    std::array< uint64_t, 3 > brineAt{}, consumedAt{};
    bool expired{}, marked{}, inspired{};
    std::weak_ptr< Entity::Chara > held;
    Action::ActionPtr tideCast;
    uint64_t nextWave{}, whirlpool{}, retract{};
    uint32_t gunHp{};
    std::weak_ptr< Entity::Chara > prey, aim;
    bool passed{}, fled{};
    std::array< uint64_t, 6 > arm{}, tentacle{};
    std::array< std::weak_ptr< Entity::Chara >, 10 > captives;
  };

  void Encounter::resetSastashaHard()
  {
    if( auto prey = m_sastashaHard->prey.lock() )
      if( auto boss = getBNpc( 4887906 ) )
        prey->removeSingleStatusEffectById( 420, boss->getId() );
    if( auto boss = getBNpc( 4888017 ) )
      boss->removeSingleStatusEffectById( 570, boss->getId() );
    if( auto target = m_sastashaHard->held.lock() )
      if( auto tentacle = getBNpc( 70002840 + m_sastashaHard->grip ) )
        for( auto id : { 149, 504 } )
          target->removeSingleStatusEffectById( id, tentacle->getId() );
    for( unsigned i = 0; i < 10; ++i )
      if( auto player = m_sastashaHard->captives[i].lock() )
        if( auto slave = getBNpc( 70002810 + i ) )
          player->removeSingleStatusEffectById( 608, slave->getId() );
    m_sastashaHard.reset();
  }

  void Encounter::updateSastashaHard( uint64_t now )
  {
    const auto t = now - m_startTime;
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    static const Action::ActionEntry signal{};
    if( m_definition.key == "DrownedWench" || m_definition.key == "DrownedCourtesans" )
    {
      if( !m_sastashaHard )
        m_sastashaHard = std::make_shared< SastashaHard >();
      auto& state = *m_sastashaHard;
      const unsigned offset = m_definition.key == "DrownedWench" ? 0 : 3;
      // Three Brines arrive at roughly twelve-second intervals. Intercepting
      // one causes Burst instead of healing the drowned crew for 30% HP.
      if( state.wave < 3 && t >= 3000 + state.wave * 12000 )
      {
        ++state.wave;
        for( unsigned i = 0; i < 3; ++i )
          if( spawnParticipant( 70002890 + offset + i ) )
            state.brineAt[i] = t + 6200 + i * 1200;
      }
      for( unsigned i = 0; i < 3; ++i )
      {
        auto brine = getBNpc( 70002890 + offset + i );
        if( !brine || !brine->isAlive() )
          continue;
        if( state.consumedAt[i] )
        {
          if( t >= state.consumedAt[i] )
          {
            brine->removeFlag( Entity::StayAlive );
            brine->setInvincibilityType( Common::InvincibilityNone );
            brine->takeDamage( brine->getHp(), false );
            state.consumedAt[i] = 0;
          }
          continue;
        }
        if( brine->getHp() <= 1 )
        {
          if( !actions.handleTargetedAction( *brine, 3034, brine->getId(), 0, 55 ) )
            continue;
        }
        else if( t >= state.brineAt[i] )
        {
          Entity::BNpcPtr recipient;
          for( unsigned j = 0; j < 3; ++j )
            if( auto ally = getBNpc( 70002867 + offset + j ); ally && ally->isAlive() &&
                ( !recipient || ally->getHpPercent() < recipient->getHpPercent() ) )
              recipient = ally;
          if( !recipient || !actions.handleTargetedAction( *brine, 3033, recipient->getId(), 0, 0, &signal ) )
            continue;
          recipient->heal( recipient->getMaxHp() * 3 / 10 );
        }
        else
          continue;
        brine->setFlag( Entity::Untargetable );
        state.consumedAt[i] = t + 3100;
      }
      return;
    }
    const bool lobster = m_definition.key == "Karlabos";
    const bool captain = m_definition.key == "CaptainMadison";
    auto boss = getBNpc( lobster ? 4887906 : captain ? 4888017 : 4888166 );
    if( !boss || !boss->isAlive() )
      return;

    // A mobile boss cannot drag the fight out of the arena and lose
    // all subsequent HP transitions when no player remains inside.
    if( captain && !isPositionInside( boss->getPos() ) )
      boss->warpTo( m_position );
    std::set< Entity::GameObjectPtr > actors;
    for( const auto& [ id, owner ] : m_pTeri->getPlayers() )
    {
      actors.insert( owner );
      OfflineParty::addActionTargets( *owner, actors, false, false );
    }
    std::vector< Entity::CharaPtr > players;
    for( const auto& actor : actors )
      if( auto p = actor->getAsPlayer(); p && p->isAlive() && isPositionInside( p->getPos() ) )
        players.push_back( p );
    if( players.empty() && captain )
      for( const auto& player : boss->getHateList() )
        if( player && player->isPlayer() && player->isAlive() && player->getTerritoryId() == m_pTeri->getGuId() )
          players.push_back( player );
    if( players.empty() )
      return;
    std::sort( players.begin(), players.end(), []( const auto& a, const auto& b ) { return a->getId() < b->getId(); } );
    auto tank = boss->hateListGetHighest();
    if( !tank || !tank->isAlive() )
      tank = players.front();
    if( !m_sastashaHard )
      m_sastashaHard = std::make_shared< SastashaHard >();
    auto& state = *m_sastashaHard;
    auto pick = [&]() {
      auto player = players[state.cursor++ % players.size()];
      if( player == tank && players.size() > 1 )
        player = players[state.cursor++ % players.size()];
      return player;
    };
    auto cast = [&]( unsigned id, const Entity::CharaPtr& target, unsigned potency ) {
      return actions.handleTargetedAction( *boss, id, target->getId(), 0, potency );
    };

    // Telegraphs with no direct damage use the sheet action without
    // requesting a player job script or a fallback attack.
    auto cue = [&]( unsigned id, const Entity::CharaPtr& target ) {
      return actions.handleTargetedAction( *boss, id, target->getId(), 0, 0, &signal );
    };

    if( lobster )
    {
      if( state.volley && !state.marked && t + 3400 >= state.nextBall && cue( 3055, tank ) )
      {
        state.marked = true;
        state.passed = state.inspired = false;
        state.claws = t + 6900;
        state.prey = tank;
        mark( boss, tank, 420, 5800 );
      }
      if( !state.expired && t + 1800 >= state.nextBall && cue( 3058, boss ) )
        state.expired = true;
      if( state.instinct && t >= state.instinct && cue( 3061, boss ) )
      {
        for( auto id : { 226, 290 } )
        {
          auto buff = StatusEffect::make_StatusEffect( id, boss, boss, 60000, 3000 );
          buff->setFlag( static_cast< uint32_t >( Flag::BuffCategory ) );
          buff->setModifier( id == 226 ? Common::ParamModifier::AttackSpeed :
                             Common::ParamModifier::DamageDealtPercent, 10 );
          boss->addStatusEffect( buff );
        }
        state.instinct = 0;
      }
      // The first volley hits one target. Later volleys overlap on two and
      // then three party members. Each helper owns its own dispellable Slime.
      if( t >= state.nextBall )
      {
        static const auto splash = attack( 105, 569, 30000 );
        const unsigned count = std::min< unsigned >( 3, ++state.volley );
        for( unsigned i = 0; i < count && i < players.size(); ++i )
          if( auto ball = spawnParticipant( 70002801 + i ) )
            actions.handleTargetedAction( *ball, 3059, pick()->getId(), 0, 0, &splash );
        // The second volley leads to Wild Instinct, not another Tail Screw.
        if( state.volley % 2 )
          state.screw = t + ( state.volley == 1 ? 7000 : 8100 );
        else
          state.instinct = t + 5600;
        state.expired = state.marked = false;
        state.nextBall = t + ( state.volley == 1 ? 29800 : state.volley % 2 ? 31000 : 24300 );
      }
      if( auto prey = state.prey.lock() )
      {
        if( !state.inspired && t + 1100 >= state.claws && cue( 3056, prey ) )
        {
          state.inspired = true;
          prey->removeSingleStatusEffectById( 420, boss->getId() );
        }
        if( t >= state.claws )
        {
          static const auto stun = attack( 100, 149, 8000 );
          prey->removeSingleStatusEffectById( 420, boss->getId() );
          if( prey->isAlive() )
            actions.handleTargetedAction( *boss, 3057, prey->getId(), 0, 0, &stun );
          state.prey.reset();
        }
        else if( !state.passed && !state.inspired )
          for( const auto& other : players )
            if( prey != other && distance( prey->getPos(), other->getPos() ) <= 1.5f )
            {
              prey->removeSingleStatusEffectById( 420, boss->getId() );
              state.prey = other;
              state.passed = true;
              mark( boss, other, 420, static_cast< uint32_t >( state.claws - t ) );
              break;
            }
      }
      if( boss->getCurrentAction() )
        return;
      if( state.screw && t >= state.screw )
      {
        if( cast( 3060, pick(), 0 ) )
          state.screw = 0;
      }
      else if( t >= state.nextImpale && cast( 3054, tank, 210 ) )
      {
        constexpr unsigned gaps[] = { 8100, 10200, 11700, 8100, 16200, 8100, 13800 };
        state.nextImpale = t + gaps[state.impale++ % 7];
      }
      return;
    }

    if( captain )
    {
      auto crew = [&]( unsigned i ) {
        return spawnParticipant( 70002810 + i, 0, 0, 0, nullptr, 0.f, tank );
      };
      auto endAim = [&]() {
        boss->removeSingleStatusEffectById( 570, boss->getId() );
        state.aim.reset();
        state.nextShot = 0;
      };
      // Opening crew and reinforcements at approximately 55%, 20% and 10%.
      // The final eight enemies must be defeated after Madison leaves.
      const unsigned hp = boss->getHpPercent();
      if( !state.fled && ( !state.wave || ( state.wave == 1 && hp <= 55 ) ||
                           ( state.wave == 2 && hp <= 20 ) || hp <= 10 ) )
      {
        if( hp <= 10 )
        {
          endAim();
          state.fled = true;
          boss->setFlag( Entity::Untargetable | Entity::Invisible | Entity::AutoAttackDisabled | Entity::Immobile );
          boss->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          for( unsigned i : { 0u, 2u, 4u, 5u, 6u, 7u, 8u, 9u } )
            crew( i );
        }
        else
        {
          for( unsigned i = 0; i < ( state.wave == 2 ? 4u : 3u ); ++i )
            crew( i );
          ++state.wave;
        }
      }
      bool alive = false;
      for( unsigned i = 0; i < 10; ++i )
      {
        auto add = getBNpc( 70002810 + i );
        if( !add )
          continue;
        auto captive = state.captives[i].lock();
        if( !add->isAlive() )
        {
          if( captive )
            captive->removeSingleStatusEffectById( 608, add->getId() );
          state.captives[i].reset();
          continue;
        }
        alive = true;
        if( add->getBNpcBaseId() == 3263 && !captive )
        {
          auto target = pick();
          if( actions.handleTargetedAction( *add, 3068, target->getId(), 0, 35 ) )
          {
            mark( add, target, 608, 12000 );
            state.captives[i] = target;
          }
        }
      }
      if( state.fled )
      {
        if( !alive )
        {
          boss->setInvincibilityType( Common::InvincibilityNone );
          boss->takeDamage( boss->getHp(), false );
        }
        return;
      }
      if( state.keelhaul || state.aimAt )
      {
        auto target = state.aim.lock();
        if( !target || !target->isAlive() )
        {
          state.keelhaul = state.aimAt = 0;
          endAim();
        }
        else if( state.keelhaul && t >= state.keelhaul )
        {
          boss->face( target->getPos() );
          if( cast( 3064, target, 145 ) )
          {
            state.keelhaul = 0;
            state.aimAt = t + 2100;
          }
        }
        else if( state.aimAt && t >= state.aimAt && cue( 3065, boss ) )
        {
          state.aimAt = 0;
          state.aim = pick();
          state.gunHp = boss->getHp();
          state.shots = 0;
          state.nextShot = t + 1250;
          mark( boss, boss, 570, 12000 );
        }
        return;
      }
      if( state.nextShot )
      {
        auto target = state.aim.lock();
        if( !target || !target->isAlive() || state.shots >= 8 ||
            ( state.shots && boss->getHp() + boss->getMaxHp() / 25 <= state.gunHp ) )
          endAim();
        else if( t >= state.nextShot && cast( 3066, target, 65 + state.shots * 15 ) )
        {
          ++state.shots;
          state.nextShot = t + 1250;
        }
        return;
      }
      if( t >= state.nextCharge )
      {
        auto target = pick();
        boss->face( target->getPos() );
        if( cue( 3063, target ) )
        {
          if( isPositionInside( target->getPos() ) )
            boss->warpTo( target->getPos() );
          constexpr unsigned gaps[] = { 9600, 18400, 10500, 11500 };
          state.nextCharge = t + gaps[state.charge++ % 4];
          state.aim = target;
          state.keelhaul = t + 1200;
        }
      }
      else if( state.plank && t >= state.plank )
      {
        static const auto sweep = attack( 115, 149, 2500 );
        if( actions.handleTargetedAction( *boss, 3067, boss->getId(), 0, 0, &sweep ) )
          state.plank = 0;
      }
      else if( t >= state.nextHorn )
      {
        boss->face( tank->getPos() );
        if( cast( 3062, tank, 195 ) )
        {
          if( state.charge )
            state.plank = t + 2200;
          state.nextHorn = t + 29600;
        }
      }
      return;
    }

    // Kraken's arms and tentacles occupy independent holes. Dead arms cannot
    // contribute to World's End. Tentacles never count towards the burst.
    if( t >= state.nextWave )
    {
      const auto phase = state.wave++;
      const unsigned arms = phase == 0 ? 2 : phase % 2 ? 4 : 6;
      const unsigned tentacles = arms == 6 ? 0 : 2;
      if( phase )
      {
        state.nextJet = t + ( tentacles ? 18000 : 31000 );
        state.nextBlot = t + 4000;
        state.inkStep = 0;
      }
      for( unsigned i = 0; i < arms; ++i )
      {
        spawnParticipant( 70002830 + i, 0, 0, 0, nullptr, 0.f, tank );
        state.arm[i] = t + 4000 + i * 1000;
      }
      for( unsigned i = arms; i < arms + tentacles; ++i )
      {
        spawnParticipant( 70002840 + i, 0, 0, 0, nullptr, 0.f, tank );
        state.tentacle[i] = t + 3200 + ( i - arms ) * 1000;
      }
      state.grabAt = tentacles ? t + 12800 : 0;
      state.grip = arms;
      state.grabStep = 0;
      state.tides = tentacles ? t + ( phase ? 57000 : 33700 ) : 0;
      state.retract = t + ( !phase ? 41000 : tentacles ? 65000 : 24300 );
      state.nextWave = state.retract + ( !phase ? 13000 : 5400 );
    }
    if( state.grabAt && t >= state.grabAt )
    {
      auto limb = getBNpc( 70002840 + state.grip );
      auto victim = state.grabStep ? state.held.lock() : pick();
      if( !limb || !limb->isAlive() || !victim || !victim->isAlive() )
      {
        if( limb && victim )
          for( auto id : { 149, 504 } )
            victim->removeSingleStatusEffectById( id, limb->getId() );
        state.grabAt = 0;
        state.held.reset();
      }
      else
      {
        // Wallop, Strangle, Seize, Hurl. The captured player is released
        // early if the party destroys the tentacle.
        const auto step = state.grabStep;
        if( actions.handleTargetedAction( *limb, 3071 + step, victim->getId(), 0, step ? 0 : 55,
                                          step ? &signal : nullptr ) )
        {
          if( !step )
          {
            state.held = victim;
            mark( limb, victim, 149, 5400 );
          }
          if( step == 2 )
          {
            victim->removeSingleStatusEffectById( 149, limb->getId() );
            mark( limb, victim, 504, 4000 );
          }
          if( step == 3 )
          {
            victim->removeSingleStatusEffectById( 504, limb->getId() );
            state.held.reset();
          }
          state.grabAt = step == 3 ? 0 : t + ( step == 2 ? 4000 : 2000 );
          ++state.grabStep;
        }
      }
    }
    if( state.retract && t >= state.retract )
    {
      for( unsigned i = 0; i < 6; ++i )
      {
        for( auto layout : { 70002830 + i, 70002840 + i } )
          if( auto limb = getBNpc( layout ) )
          {
            limb->hateListClear();
            removeBNpc( layout );
            m_pTeri->removeActor( limb );
          }
        state.arm[i] = state.tentacle[i] = 0;
      }
      state.retract = 0;
    }
    unsigned living = 0;
    for( unsigned i = 0; i < 6; ++i )
    {
      if( auto arm = getBNpc( 70002830 + i ); arm && arm->isAlive() )
      {
        ++living;
        if( t >= state.arm[i] )
        {
          auto target = pick();
          arm->face( target->getPos() );
          actions.handleTargetedAction( *arm, distance( arm->getPos(), target->getPos() ) < 5 ? 3077 : 3076,
                                        arm->getId(), 0, 65 );
          state.arm[i] = t + 6000;
        }
      }
      if( auto tentacle = getBNpc( 70002840 + i ); tentacle && tentacle->isAlive() && t >= state.tentacle[i] &&
          ( state.grip != i || state.held.expired() ) )
      {
        actions.handleTargetedAction( *tentacle, 3075, pick()->getId(), 0, 65 );
        state.tentacle[i] = t + 3000;
      }
    }
    if( state.tides && t >= state.tides && !boss->getCurrentAction() && cue( 3266, boss ) )
    {
      state.tideCast = boss->getCurrentAction();
      state.tides = 0;
      state.whirlpool = t + 5400;
    }
    if( state.whirlpool && t >= state.whirlpool )
    {
      state.whirlpool = 0;
      if( living && state.tideCast && !state.tideCast->isInterrupted() )
      {
        const auto pos = pick()->getPos();
        if( auto spout = spawnParticipant( 70002849, 0, 0, 0, &pos ) )
        {
          spout->warpTo( pos );
          actions.handleTargetedAction( *spout, 3267, spout->getId(), 0, 65 * living );
        }
      }
    }
    if( boss->getCurrentAction() )
      return;
    static const auto ink = attack( 125, 571, 10000 );
    if( t >= state.nextBlot )
    {
      auto target = pick();
      auto blot = Action::make_Action( boss, 3070, 0 );
      blot->setPos( target->getPos() );
      if( blot->init( 155 ) && blot->preCheck() )
      {
        boss->setCurrentAction( blot );
        blot->start();
        // Open with three Blots between Jets. Later mixed waves begin
        // with two quick Blots, then interleave them with Jets.
        const auto step = state.inkStep++;
        if( state.wave == 1 )
          state.nextBlot = step < 2 ? t + ( step ? 12000 : 12500 ) : state.nextWave;
        else
          state.nextBlot = t + ( step == 0 || state.wave % 2 ? 7100 : 14500 );
      }
    }
    else if( t >= state.nextJet )
    {
      boss->face( pick()->getPos() );
      if( actions.handleTargetedAction( *boss, 3069, boss->getId(), 0, 0, &ink ) )
        state.nextJet = state.wave == 1 ? ( t < 18000 ? t + 12000 : state.nextWave ) : t + 15000;
    }
  }
}
