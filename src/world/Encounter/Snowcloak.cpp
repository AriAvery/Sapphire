#include "Encounter.h"
#include "Action/Action.h"
#include "Action/ActionResultBuilder.h"
#include "Actor/BNpc.h"
#include "Actor/Player.h"
#include "Manager/ActionMgr.h"
#include "Network/Util/PacketUtil.h"
#include "StatusEffect/StatusEffect.h"
#include "Territory/InstanceContent.h"
#include "Util/UtilMath.h"
#include "xiv_offline/OfflineParty.h"

#include <algorithm>
#include <cmath>

namespace Sapphire::World::Encounter
{
  namespace
  {
    using Point = Common::Vector3;
    using Common::Util::distance;
    constexpr uint32_t cutters[] = { 70002719, 70002720, 70002721, 70002724, 70002725, 70002726 };

    std::vector< Entity::PlayerPtr > party( Sapphire::Territory& zone, const Encounter& fight )
    {
      std::set< Entity::GameObjectPtr > actors;
      for( const auto& [ id, owner ] : zone.getPlayers() )
      {
        actors.insert( owner );
        OfflineParty::addActionTargets( *owner, actors, false, false );
      }
      std::vector< Entity::PlayerPtr > result;
      for( const auto& actor : actors )
        if( auto player = actor->getAsPlayer(); player && player->isAlive() && fight.isPositionInside( player->getPos() ) )
          result.push_back( player );
      std::sort( result.begin(), result.end(), []( const auto& a, const auto& b ) { return a->getId() < b->getId(); } );
      return result;
    }

    void chill( const Entity::BNpcPtr& boss, const Entity::PlayerPtr& player )
    {
      if( player->hasStatusEffect( 487 ) )
        return;
      auto old = player->getStatusEffectById( 606 );
      auto stacks = old ? old->getParam() + 1 : 1;
      if( old )
        player->removeSingleStatusEffectById( 606 );
      bool frozen = stacks >= 4;
      auto effect = StatusEffect::make_StatusEffect( frozen ? 487 : 606, boss, player, frozen ? 9000 : 60000, 3000 );
      auto flags = static_cast< uint32_t >( Common::StatusEffectFlag::DebuffCategory ) |
                   static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath );
      if( frozen )
      {
        flags |= static_cast< uint32_t >( Common::StatusEffectFlag::LockMovement ) |
                 static_cast< uint32_t >( Common::StatusEffectFlag::LockActions );
        effect->setModifier( Common::ParamModifier::TickDamage, 100 );
      }
      else
        effect->setParam( stacks );
      effect->setFlag( flags );
      player->addStatusEffect( effect );
    }

    struct Cast
    {
      unsigned ms, id;
    };
  }

  struct Encounter::Snowcloak
  {
    unsigned step{};
    uint64_t nextTick{}, start{};
    std::map< uint32_t, Point > goals;
    Action::ActionPtr cast;

    uint64_t drift{}, edge{}, nextBomb{};
    unsigned tundra{}, cold{}, bombs{};
    std::map< uint32_t, Point > previous;
    std::map< uint32_t, uint64_t > moved;
    std::vector< Action::ActionPtr > waves;

    unsigned size[6]{}, nextCutter{}, ogres{};
    uint64_t nextSpawn{}, nextOgre{}, launch{};
    Action::ActionPtr smash[2];

    uint64_t moon{}, pierce{}, shatter{};
    unsigned volley{}, first{};
    bool lunar{};
    std::optional< Point > pillar;
  };

  void Encounter::resetSnowcloak()
  {
    for( const auto& player : party( *m_pTeri, *this ) )
      for( auto id : { 606, 487, 202 } )
        player->removeSingleStatusEffectById( id );
    m_snow.reset();
  }

  std::optional< Point > Encounter::snowcloakGoal( uint32_t id ) const
  {
    if( m_snow )
      if( auto it = m_snow->goals.find( id ); it != m_snow->goals.end() )
        return it->second;
    return {};
  }

  bool Encounter::behindIcicle( const Point& pos ) const
  {
    auto boss = getBNpc( 70002743 );
    if( !boss || !m_snow || !m_snow->pillar )
      return false;
    auto iceActor = getBNpc( m_snow->first + 2 );
    if( !iceActor || !iceActor->isAlive() )
      return false;
    auto ray = pos - boss->getPos();
    auto ice = *m_snow->pillar - boss->getPos();
    float length = ray.x * ray.x + ray.z * ray.z;
    float proj = ice.x * ray.x + ice.z * ray.z;
    if( proj <= 0 || proj >= length )
      return false;
    float cross = ice.x * ray.z - ice.z * ray.x;
    return cross * cross <= 2.5f * 2.5f * length;
  }

  void Encounter::updateSnowcloak( uint64_t now )
  {
    if( !m_snow )
      m_snow = std::make_shared< Snowcloak >();
    auto& state = *m_snow;
    if( now < state.nextTick )
      return;
    state.nextTick = now + 100;
    state.goals.clear();
    auto players = party( *m_pTeri, *this );
    auto boss = getBNpc( m_definition.key == "Wandil" ? 70002712 : m_definition.key == "Yeti" ? 70002727 : 70002743 );
    if( !boss || !boss->isAlive() || players.empty() )
      return;
    if( !state.start )
      state.start = m_startTime;
    const auto elapsed = now >= state.start ? now - state.start : 0;
    auto tank = boss->hateListGetHighest();
    if( !tank || !tank->isAlive() )
      tank = players.front();
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    auto notice = [&]( const std::string& msg ) {
      for( const auto& [ id, player ] : m_pTeri->getPlayers() )
        Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage, msg );
    };
    auto dismiss = [&]( const Entity::BNpcPtr& actor ) {
      if( !actor )
        return;
      if( auto cast = actor->getCurrentAction() )
        cast->interrupt();
      if( !actor->getHateList().empty() )
        actor->hateListClear();
      removeBNpc( actor->getLayoutId() );
      m_pTeri->removeActor( actor );
    };
    auto use = [&]( unsigned id, unsigned potency, bool targeted = false ) {
      boss->face( tank->getPos() );
      return actions.handleTargetedAction( *boss, id, targeted ? tank->getId() : boss->getId(), 0, potency );
    };

    if( m_definition.key == "Wandil" )
    {
      // The room hit (3079) follows the two-second warning (3080) by five seconds.
      for( const auto& player : players )
      {
        auto id = player->getId();
        auto pos = player->getPos();
        if( state.previous.count( id ) && distance( pos, state.previous[id] ) > 0.08f )
          state.moved[id] = now;
        state.previous[id] = pos;
        // Find a reachable gap between Cold Wave circles while there
        // is still time to move. The frozen perimeter shrinks this search.
        auto safe = [&]( const Point& point ) {
          return std::none_of( state.waves.begin(), state.waves.end(), [&]( const auto& wave ) {
            return wave && !wave->isInterrupted() && distance( point, wave->getPos() ) < 8.6f;
          } );
        };
        if( !safe( pos ) || ( state.tundra && distance( pos, getPos() ) > 12.f ) )
        {
          float best = 100.f;
          for( float radius : { 4.f, 8.f, 11.f } )
            for( int i = 0; i < 16; ++i )
            {
              float angle = 0.3926991f * i;
              auto point = getPos() + Point{ radius * std::sin( angle ), 0.f, radius * std::cos( angle ) };
              auto delta = distance( point, pos );
              if( delta < best && safe( point ) )
              {
                best = delta;
                state.goals[id] = point;
              }
            }
        }
        else if( state.drift && now + 1800 >= state.drift )
        {
          auto dir = pos.x < getPos().x ? 1.f : -1.f;
          state.goals[id] = pos + Point{ dir * 4.f, 0, 0 };
        }
        if( state.tundra && distance( pos, getPos() ) > 12.f )
        {
          if( !state.goals.count( id ) )
            state.goals[id] = getPos();
          if( now >= state.edge )
          {
            chill( boss, player );
            player->takeDamage( 230, true, boss->getId() );
          }
        }
      }
      if( now >= state.edge )
        state.edge = now + 3000;
      auto current = boss->getCurrentAction();
      if( state.cast && state.cast != current )
      {
        if( !state.cast->isInterrupted() )
        {
          if( state.cast->getId() == 3080 )
            state.drift = now + 5000;
          else if( state.cast->getId() == 3082 )
          {
            state.tundra = 1;
            notice( "Tundra closes in. Move away from the frozen edge!" );
          }
        }
        state.cast.reset();
      }
      if( state.drift && now >= state.drift )
      {
        auto helper = spawnParticipant( 70002755 );
        if( helper )
          actions.handleTargetedAction( *helper, 3079, helper->getId(), 0, 85 );
        for( const auto& player : players )
          if( state.moved[player->getId()] + 400 < now )
            chill( boss, player );
        state.drift = 0;
      }
      for( auto& wave : state.waves )
        if( wave && wave != wave->getSourceChara()->getCurrentAction() )
        {
          if( !wave->isInterrupted() )
            for( const auto& player : players )
              if( distance( wave->getPos(), player->getPos() ) <= 8.f )
                chill( boss, player );
          wave.reset();
        }

      if( now >= state.nextBomb && now >= m_startTime + 12000 )
      {
        for( unsigned i = 0; i < ( boss->getHpPercent() <= 50 ? 2u : 1u ); ++i )
          spawnParticipant( 70002707 + state.bombs++ % 5, 0, 0, 0, nullptr, 0.f, tank );
        state.nextBomb = now + 47000;
      }
      constexpr Cast pattern[] = { { 8400, 3080 }, { 19600, 3083 }, { 30800, 3084 }, { 36500, 3080 },
                                   { 40700, 3083 } };
      // Tundra starts at 36-67s in full pulls, consistently below half HP.
      // Its recovery and the subsequent four-action cycle are stable.
      constexpr Cast loop[] = { { 8200, 3084 }, { 10900, 3080 }, { 15100, 3083 }, { 29400, 3080 } };
      if( !current && !state.tundra && boss->getHpPercent() <= 45 && use( 3082, 0 ) )
      {
        state.cast = boss->getCurrentAction();
        state.start = now;
        state.step = 0;
        return;
      }
      const bool opening = state.start == m_startTime;
      auto step = opening ? pattern[state.step] : loop[state.step];
      if( current || elapsed < step.ms || !use( step.id, step.id == 3084 ? 160 : 0, step.id == 3084 ) )
        return;
      state.cast = boss->getCurrentAction();
      if( step.id == 3083 )
      {
        state.waves.clear();
        // One to three target circles in the archived casts, including
        // several single-target late waves.
        const auto count = std::min< size_t >( 1 + state.cold++ % 3, players.size() );
        for( unsigned i = 0; i < count; ++i )
        {
          auto helper = spawnParticipant( 70002750 + i );
          auto target = players[( i + state.cold ) % players.size()];
          if( helper && actions.handleTargetedAction( *helper, 3111, target->getId(), 0, 65 ) )
            state.waves.push_back( helper->getCurrentAction() );
        }
      }
      if( ++state.step == ( opening ? std::size( pattern ) : std::size( loop ) ) )
      {
        state.start += opening ? 43700 : 30300;
        state.step = 0;
      }
      return;
    }

    if( m_definition.key == "Yeti" )
    {
      auto current = boss->getCurrentAction();
      if( now >= m_startTime + 7800 && now >= state.nextSpawn )
      {
        for( unsigned j = 0; j < 6; ++j )
        {
          auto i = state.nextCutter++ % 6;
          auto cutter = getBNpc( cutters[i] );
          if( ( cutter && cutter->isAlive() ) || getBNpc( 70002744 + i ) )
            continue;
          // Place the next Icecutter in the tank's sector, beyond Buffet.
          auto path = tank->getPos() - boss->getPos();
          float length = distance( tank->getPos(), boss->getPos() );
          if( length < 0.1f )
            path = { 1.f, 0.f, 0.f };
          else
            path = path * ( 1.f / length );
          auto side = Point{ path.z, 0.f, -path.x } * ( i % 2 ? 3.f : -3.f );
          Point pos = boss->getPos() + path * 11.f + side;
          if( distance( pos, getPos() ) > 17.f )
            pos = getPos() + path * 13.f + side;
          spawnParticipant( cutters[i], 0, 0, 0, &pos, 0.f, tank );
          break;
        }
        state.nextSpawn = now + 12100;
      }
      if( now >= m_startTime + 24500 && now >= state.nextOgre )
      {
        spawnParticipant( 70002722 + state.ogres++ % 2, 0, 0, 0, nullptr, 0.f, tank );
        state.nextOgre = now + 70600;
      }

      // Snapshot the cone at cast start. Recheck the position of each
      // spriggan or boulder at impact even if the boss has turned since.
      auto inCone = []( const Action::ActionPtr& cast, const Point& pos ) {
        auto offset = pos - cast->getSourceChara()->getPos();
        auto forward = offset.x * std::sin( cast->getRot() ) + offset.z * std::cos( cast->getRot() );
        return forward > 0 && forward * forward * 2 >= offset.x * offset.x + offset.z * offset.z;
      };
      auto resolve = [&]( Action::ActionPtr& cast ) {
        if( !cast || cast == cast->getSourceChara()->getCurrentAction() )
          return;
        if( !cast->isInterrupted() )
          for( unsigned i = 0; i < 6; ++i )
          {
            auto ball = getBNpc( 70002744 + i );
            auto cutter = getBNpc( cutters[i] );
            auto actor = ball ? ball : cutter;
            if( !actor || !actor->isAlive() || !inCone( cast, actor->getPos() ) )
              continue;
            if( cast->getId() == 3087 )
            {
              if( !ball )
              {
                auto pos = cutter->getPos();
                dismiss( cutter );
                ball = spawnParticipant( 70002744 + i, 0, 0, 0, &pos );
                state.size[i] = 0;
              }
              if( ball && state.size[i] < 3 )
              {
                ++state.size[i];
                notice( state.size[i] == 3 ? "A large snowball is ready!" :
                        state.size[i] == 2 ? "A snowball grows larger." :
                        "Frozen Mist formed a snowball. Strike it to launch it at the Yeti!" );
              }
            }
            else if( ball && distance( ball->getPos(), cast->getSourceChara()->getPos() ) <= 8.f )
              dismiss( ball );
          }
        cast.reset();
      };
      resolve( state.cast );
      for( unsigned i = 0; i < 2; ++i )
      {
        resolve( state.smash[i] );
        auto ogre = getBNpc( 70002722 + i );
        if( ogre && ogre->getCurrentAction() )
          state.smash[i] = ogre->getCurrentAction();
      }

      const bool assist = std::any_of( players.begin(), players.end(), []( const auto& p ) {
        return OfflineParty::isCompanion( p->getId() );
      } );
      const bool interrupt = current && current->getId() == 3089 && !current->isInterrupted();
      for( unsigned i = 0; i < 6; ++i )
      {
        auto ball = getBNpc( 70002744 + i );
        if( !ball || !state.size[i] )
          continue;
        // A direct hit launches even a small ball. Companions save a
        // boulder for Northerlies, otherwise wait for full growth.
        if( ball->getHp() == ball->getMaxHp() &&
            ( !assist || now < state.launch || ( !interrupt && ( state.size[i] < 3 || state.step == 7 ) ) ) )
          continue;
        constexpr unsigned damage[] = { 0, 2084, 10418, 31253 };
        Action::ActionResultBuilder boulder( ball, state.size[i] == 1 ? 3090 : 3239, 1.f,
                                             m_pTeri->getAsInstanceContent()->getNextActionResultId(), 0 );
        boulder.setMainTarget( boss->getId() );
        boulder.sendActionResults( { boss } );
        if( interrupt )
        {
          current->interrupt();
          boss->setCurrentAction( nullptr );
          notice( "The snowball interrupts Northerlies!" );
        }
        boss->takeDamage( damage[state.size[i]], true, ball->getId() );
        dismiss( ball );
        state.size[i] = 0;
        state.launch = now + 1500;
        if( !boss->isAlive() || interrupt )
          return;
      }

      constexpr Cast pattern[] = { { 9200, 3087 }, { 15400, 3088 }, { 22600, 3087 }, { 32900, 3087 },
                                   { 40200, 3087 }, { 47400, 3088 }, { 57500, 3087 }, { 64000, 3089 } };
      auto step = pattern[state.step];
      if( current || elapsed < step.ms || !use( step.id, step.id == 3089 ? 295 : step.id == 3087 ? 100 : 145 ) )
        return;
      if( step.id == 3089 )
      {
        notice( "Strike a snowball to interrupt Northerlies!" );
        state.launch = now + 1200;
        state.step = 0;
        state.start = now + 6900;
      }
      else
      {
        state.cast = boss->getCurrentAction();
        ++state.step;
      }
      return;
    }

    // Fenrir alternates a normal fall and one with Lunar Cry. In both
    // cases two icicles launch and the remaining one later shatters.
    if( state.moon && now >= state.moon )
    {
      state.moon = 0;
      state.first = 70002734 + state.volley++ % 3 * 3;
      for( unsigned i = 0; i < 3; ++i )
      {
        auto angle = state.volley * 0.72f + i * 2.0944f;
        auto pos = getPos() + Point{ 9.f * std::sin( angle ), 0.f, 9.f * std::cos( angle ) };
        if( auto ice = spawnParticipant( state.first + i, 0, 0, 0, &pos ) )
        {
          actions.handleTargetedAction( *ice, 3095, ice->getId(), 0, 115 );
          if( i == 2 )
            state.pillar = pos;
        }
      }
      state.pierce = now + 5100;
      state.shatter = now + 17100;
    }
    if( state.pierce && now >= state.pierce )
    {
      for( unsigned i = 0; i < 2; ++i )
        if( auto ice = getBNpc( state.first + i ) )
        {
          auto target = players[( i + state.volley ) % players.size()];
          ice->face( target->getPos() );
          actions.handleTargetedAction( *ice, 3096, ice->getId(), 0, 155 );
        }
      state.pierce = 0;
    }
    if( state.shatter )
    {
      if( state.lunar && state.pillar && now < state.shatter - 2500 )
      {
        auto path = *state.pillar - boss->getPos();
        auto length = distance( *state.pillar, boss->getPos() );
        if( length > 0.1f )
          for( const auto& player : players )
            state.goals[player->getId()] = *state.pillar + path * ( 3.5f / length );
      }
      if( now >= state.shatter - 9000 )
        for( unsigned i = 0; i < 2; ++i )
          if( auto ice = getBNpc( state.first + i ) )
            dismiss( ice );
      if( now >= state.shatter && state.pillar )
      {
        if( auto ice = getBNpc( state.first + 2 ) )
          actions.handleTargetedAction( *ice, 3097, ice->getId(), 0, 160 );
        state.pillar.reset();
      }
      if( now >= state.shatter + 5200 )
      {
        dismiss( getBNpc( state.first + 2 ) );
        state.shatter = 0;
      }
    }

    constexpr Cast pattern[] = { { 7800, 3100 }, { 13800, 3101 }, { 24200, 3235 }, { 28400, 3101 },
                                 { 41600, 3100 }, { 51700, 3235 }, { 59000, 3103 }, { 69800, 3102 } };
    auto step = pattern[state.step];
    if( boss->getCurrentAction() || elapsed < step.ms )
      return;
    if( step.id == 3102 )
    {
      auto victim = tank;
      for( const auto& player : players )
        if( player->hasStatusEffect( 487 ) )
        {
          victim = player;
          break;
        }
      actions.handleTargetedAction( *boss, 3102, victim->getId(), 0, victim->hasStatusEffect( 487 ) ? 380 : 170 );
    }
    else if( !use( step.id, step.id == 3100 ? 145 : step.id == 3103 ? 260 : 0 ) )
      return;
    if( step.id == 3235 )
    {
      state.moon = now + 2100;
      state.lunar = state.step == 5;
      if( state.lunar )
        notice( "Lunar Cry approaches! Hide behind the remaining icicle." );
    }
    if( step.id == 3101 )
    {
      auto storm = spawnParticipant( 70002754 );
      if( storm )
        actions.handleTargetedAction( *storm, 3099, storm->getId(), 0, 115 );
    }
    if( ++state.step == std::size( pattern ) )
    {
      state.step = 2;
      state.start += 61500;
    }
  }
}
