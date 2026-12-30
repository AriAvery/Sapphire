#include "Encounter.h"
#include "Action/Action.h"
#include "Action/NpcTiming.h"
#include "Actor/BNpc.h"
#include "Actor/EventObject.h"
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

    constexpr uint32_t spirits[] = { 4753174, 4753175, 4753176, 4753177, 4894702, 4894703 };
    constexpr uint32_t grooms[] = { 4753801, 4753802, 4753803, 4753804, 4895750, 4895751, 4902926, 4902927, 4902928 };
    constexpr uint32_t gargoyles[] = { 4753450, 4753789, 4753790, 4753791, 4753793, 4753794 };
    constexpr uint32_t vodorigas[] = { 4753449, 4753795, 4753796, 4753797 };

    Entity::EventObjectPtr portalObject( InstanceContent& instance, unsigned index )
    {
      return instance.getEObjByName( index ? "sgpl_w_lvd_void01_large_" + std::to_string( index ) :
                                             "sgpl_w_lvd_void01_large" );
    }

    void showPortals( InstanceContent& instance, bool spareBody, bool on )
    {
      for( unsigned i = spareBody ? 6 : 0; i < ( spareBody ? 14u : 6u ); ++i )
        if( auto portal = portalObject( instance, i ) )
          portal->setState( on ? 47 : 48 );
    }

    void notice( Sapphire::Territory& zone, const std::string& text )
    {
      for( const auto& [ id, player ] : zone.getPlayers() )
        Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage, text );
    }

    // A room may contain virtual party members that have no territory cell.
    std::vector< Entity::PlayerPtr > partyInRoom( Sapphire::Territory& zone, const Encounter& fight )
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

    void stack( const Entity::BNpcPtr& source, const Entity::CharaPtr& target, bool power )
    {
      const auto id = power ? 443 : 202;
      auto old = target->getStatusEffectById( id );
      const auto count = old ? std::min( 8, old->getParam() + 1 ) : 1;
      if( old )
        target->removeSingleStatusEffectById( id );
      auto effect = StatusEffect::make_StatusEffect( id, source, target, power ? 600000 : 60000, 3000 );
      effect->setFlag( static_cast< uint32_t >( power ? Common::StatusEffectFlag::BuffCategory :
                                                      Common::StatusEffectFlag::DebuffCategory ) |
                       static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath ) );
      effect->setParam( count );
      effect->setModifier( power ? Common::ParamModifier::DamageDealtPercent : Common::ParamModifier::DamageTakenPercent, count * 10 );
      target->addStatusEffect( effect );
    }

    void bleed( const Entity::BNpcPtr& source, const Entity::PlayerPtr& target )
    {
      if( target->hasStatusEffect( 273 ) )
        return;
      auto effect = StatusEffect::make_StatusEffect( 273, source, target, 6500, 3000 );
      effect->setFlag( static_cast< uint32_t >( Common::StatusEffectFlag::DebuffCategory ) |
                       static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath ) );
      effect->setModifier( Common::ParamModifier::TickDamage, 70 );
      target->addStatusEffect( effect );
    }

    void advance( Entity::BNpc& actor, const Point& destination, float step, uint64_t now )
    {
      const auto pos = actor.getPos();
      const auto remaining = distance( pos, destination );
      if( remaining < 0.1f )
        return;
      actor.face( destination );
      actor.setPos( pos + ( destination - pos ) * std::min( 1.f, step / remaining ), false );
      actor.sendPositionUpdate( now );
    }
  }

  struct Encounter::TamTaraHard
  {
    uint64_t moveAt{};
    std::map< uint32_t, Point > destinations;
    std::weak_ptr< Entity::Chara > quarry, arrow;
    unsigned cycle{}, arrows{}, men{};
    std::set< uint32_t > dead;
    bool called{};

    unsigned wave{};
    std::map< uint32_t, uint64_t > bursts;
    Action::ActionPtr cloud, nebula;
    std::optional< Point > pool;
    uint64_t poolUntil{};

    uint64_t weddingAt{}, lineAt{}, eyeAt{};
    unsigned weddings{}, runes{}, summoned{};
  };

  std::optional< Point > Encounter::tamTaraDestination( uint32_t playerId ) const
  {
    if( m_crypt )
      if( auto it = m_crypt->destinations.find( playerId ); it != m_crypt->destinations.end() )
        return it->second;
    return {};
  }

  std::optional< Point > Encounter::cloudcover() const
  {
    return m_crypt ? m_crypt->pool : std::nullopt;
  }

  void Encounter::resetTamTaraHard()
  {
    for( const auto& player : partyInRoom( *m_pTeri, *this ) )
      for( auto id : { 202, 273, 378 } )
        player->removeSingleStatusEffectById( id );
    if( auto instance = m_pTeri->getAsInstanceContent(); instance && m_definition.key != "Liavinne" )
      showPortals( *instance, m_definition.key == "SpareBody", false );
    m_crypt.reset();
  }

  void Encounter::updateTamTaraHard( uint64_t now )
  {
    if( !m_crypt )
      m_crypt = std::make_shared< TamTaraHard >();
    auto& state = *m_crypt;
    if( now < state.moveAt )
      return;
    state.moveAt = now + 200;
    state.destinations.clear();
    const auto elapsed = now - m_startTime;
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    auto players = partyInRoom( *m_pTeri, *this );
    auto instance = m_pTeri->getAsInstanceContent();
    if( players.empty() || !instance )
      return;

    auto dismiss = [&]( const Entity::BNpcPtr& actor ) {
      if( !actor->getHateList().empty() )
        actor->hateListClear();
      removeBNpc( actor->getLayoutId() );
      m_pTeri->removeActor( actor );
    };
    auto portal = [&]( unsigned index ) {
      auto object = portalObject( *instance, index );
      return object ? object->getPos() : getPos();
    };

    if( auto boss = getBNpc( 4746722 ); boss && boss->isAlive() )
    {
      // The first volley in the 2016 pull landed at 25.2 and 33.0s.
      // Subsequent waves are relative to the pull, not the last AI tick.
      const unsigned cycle = elapsed / 39600;
      const auto phase = elapsed % 39600;
      if( cycle != state.cycle )
      {
        state.cycle = cycle;
        state.called = false;
        state.arrows = state.men = 0;
        state.arrow.reset();
        state.dead.clear();
      }
      if( phase < 9800 )
        return;
      auto tank = boss->hateListGetHighest();
      auto choose = [&]( unsigned slot ) {
        auto eligible = players;
        if( tank && players.size() > 1 )
          eligible.erase( std::remove( eligible.begin(), eligible.end(), tank ), eligible.end() );
        return eligible[ slot % eligible.size() ];
      };
      if( !state.called )
      {
        auto quarry = choose( cycle );
        state.quarry = quarry;
        state.called = true;
        actions.handleTargetedAction( *boss, 2390, quarry->getId(), 0, 85 );
        notice( *m_pTeri, "The dead pursue " + quarry->getName() + "! Gather together and let Rotting Arrow kill them." );
        for( unsigned i = 0; i < std::min( 2u, cycle + 1 ); ++i )
          spawnParticipant( 4752761 + i, 0, 0, 0, nullptr, 0.f, quarry );
      }
      auto quarry = state.quarry.lock();
      if( !quarry || !quarry->isAlive() )
        state.quarry = quarry = choose( cycle );
      // Stagger the procession. Later arrivals join the chase before
      // the first arrow, without a synchronized opening melee swing.
      if( state.men < std::min( 14u, 7u + 3u * cycle ) && phase >= 10600 + 600 * state.men )
        spawnParticipant( 4752747 + state.men++, 0, 0, 0, nullptr, 0.f, quarry );
      const auto arrowAt = state.arrows ? 31800u : 24200u;
      if( state.arrows < 2 && phase + 4500 >= arrowAt && state.arrow.expired() )
      {
        auto marked = choose( cycle + state.arrows + 1 );
        state.arrow = marked;
        notice( *m_pTeri, "Rotting Arrow targets " + marked->getName() + "! Stand with the pursuing zombies." );
      }
      auto marked = state.arrow.lock();
      bool fire = state.arrows < 2 && phase >= arrowAt && !boss->hasAction();
      if( fire )
      {
        if( !marked || !marked->isAlive() )
          marked = quarry;
        fire = actions.handleTargetedAction( *boss, 2391, marked->getId(), 0, 120 );
        if( fire )
        {
          ++state.arrows;
          state.arrow.reset();
        }
      }
      // Only a player kill or a survivor of Tantrum explodes. An arrow
      // removes a zombie without granting a kill or applying vulnerability.
      bool pursuing = false;
      for( unsigned layout = 4752747; layout <= 4752762; ++layout )
      {
        auto add = getBNpc( layout );
        if( !add || state.dead.count( layout ) )
          continue;
        const bool bestMan = layout <= 4752760;
        if( !add->isAlive() || phase >= 37900 )
        {
          if( bestMan )
          {
            actions.handleTargetedAction( *boss, 2394, boss->getId(), 0, 26 );
            for( const auto& player : players )
              stack( boss, player, false );
          }
          if( add->isAlive() )
            dismiss( add );
          state.dead.insert( layout );
          continue;
        }
        if( fire && distance( add->getPos(), marked->getPos() ) <= 10.f )
        {
          dismiss( add );
          continue;
        }
        pursuing = true;
        if( distance( add->getPos(), quarry->getPos() ) > 1.5f )
          advance( *add, quarry->getPos(), bestMan ? 0.42f : 0.32f, now );
        else if( !bestMan && !quarry->hasStatusEffect( 378 ) )
        {
          actions.handleTargetedAction( *add, 2395, quarry->getId(), 0, 35 );
          auto bind = StatusEffect::make_StatusEffect( 378, add, quarry, 4000, 3000 );
          bind->setFlag( static_cast< uint32_t >( Common::StatusEffectFlag::LockMovement ) |
                         static_cast< uint32_t >( Common::StatusEffectFlag::DebuffCategory ) |
                         static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath ) );
          quarry->addStatusEffect( bind );
        }
      }
      if( pursuing )
        for( const auto& player : players )
          if( player != tank )
            state.destinations[ player->getId() ] = quarry->getPos();
      return;
    }

    if( auto boss = getBNpc( 4752990 ); boss && boss->isAlive() )
    {
      auto paiyo = getBNpc( 4752989 );
      if( !paiyo || !paiyo->isAlive() )
      {
        if( !state.nebula && !boss->hasAction() )
        {
          notice( *m_pTeri, "Paiyo Reiyo has fallen! Spare Body begins casting Black Nebula." );
          if( actions.handleTargetedAction( *boss, 2398, boss->getId(), 0, 9999 ) )
            state.nebula = boss->getCurrentAction();
        }
        else if( state.nebula && state.nebula != boss->getCurrentAction() )
        {
          if( state.nebula->isInterrupted() )
            state.nebula.reset();
          else
            setStatus( EncounterStatus::FAIL );
        }
        return;
      }

      auto cast = boss->getCurrentAction();
      if( state.cloud && state.cloud != cast )
      {
        if( !state.cloud->isInterrupted() )
        {
          state.pool = state.cloud->getPos();
          state.poolUntil = now + 14000;
          if( distance( *state.pool, paiyo->getPos() ) <= 6.f )
            paiyo->takeDamage( 900, false );
        }
        state.cloud.reset();
      }
      if( cast && cast->getId() == 2397 )
        state.cloud = cast;
      if( state.pool && now >= state.poolUntil )
        state.pool.reset();
      if( state.pool )
        for( const auto& player : players )
          if( distance( player->getPos(), *state.pool ) <= 6.f )
            bleed( boss, player );

      // Four spirits, six spirits, then two large souls. Portal objects
      // supply the actual rim positions instead of the storage layouts.
      if( elapsed >= 9200 + state.wave * 20700 )
      {
        if( !state.wave )
          showPortals( *instance, true, true );
        const unsigned phase = state.wave % 3;
        const unsigned count = phase == 0 ? 4 : phase == 1 ? 6 : 2;
        notice( *m_pTeri, "Intercept the approaching souls before they reach Paiyo Reiyo!" );
        for( unsigned i = 0; i < count; ++i )
        {
          auto start = portal( 6 + ( state.wave + i * 8 / count ) % 8 );
          spawnParticipant( phase == 2 ? 4753178 + i : spirits[ i ], 0, 0, 0, &start );
        }
        ++state.wave;
      }
      auto tank = boss->hateListGetHighest();
      const auto center = paiyo->getPos();
      for( auto layout : { 4753174, 4753175, 4753176, 4753177, 4894702, 4894703, 4753178, 4753179 } )
      {
        auto orb = getBNpc( layout );
        if( !orb || !orb->isAlive() )
          continue;
        if( auto burst = state.bursts.find( layout ); burst != state.bursts.end() )
        {
          if( now >= burst->second )
          {
            dismiss( orb );
            state.bursts.erase( burst );
          }
          continue;
        }
        const bool large = orb->getBNpcBaseId() == 3052;
        advance( *orb, center, large ? 0.24f : 0.31f, now );
        const auto pos = orb->getPos();
        const float remaining = distance( pos, center );
        const bool touched = std::any_of( players.begin(), players.end(), [&]( const auto& player ) {
          return distance( player->getPos(), pos ) <= 2.f;
        } );
        const bool absorbed = distance( boss->getPos(), pos ) <= 2.f;
        if( touched || absorbed || remaining <= 1.f )
        {
          const auto action = large ? 2399u : 2400u;
          actions.handleTargetedAction( *orb, action, orb->getId(), 0, large ? 210 : 90 );
          const bool hit = remaining <= ( large ? 12.f : 6.f );
          if( hit )
            paiyo->takeDamage( large ? 2450 : 1200, false );
          if( hit || absorbed )
          {
            actions.handleTargetedAction( *orb, 2401, boss->getId(), 0 );
            stack( orb, boss, true );
          }
          // Removing the caster invalidates queued damage. Hide the orb now
          // and release its layout after the impact task has run.
          orb->setFlag( Entity::Invisible );
          state.bursts[ layout ] = now + Action::integrityDelayMs( true, action ) + 200;
          continue;
        }

        // Give every available interceptor a different lane. The tank
        // keeps the cleave and the cloud away from the NPC in the center.
        Entity::PlayerPtr nearest;
        for( const auto& player : players )
          if( player != tank && !state.destinations.count( player->getId() ) &&
              ( !nearest || distance( pos, player->getPos() ) < distance( pos, nearest->getPos() ) ) )
            nearest = player;
        if( nearest )
          state.destinations[ nearest->getId() ] = pos;
      }
      return;
    }

    auto avere = getBNpc( 4753366 );
    auto edda = getBNpc( 4753365 );
    if( !avere || !avere->isAlive() || !edda )
      return;
    const auto center = edda->getPos();
    for( const auto& player : players )
      if( distance( player->getPos(), center ) < 3.5f )
        bleed( edda, player );

    if( !state.weddingAt )
    {
      showPortals( *instance, false, true );
      state.weddingAt = m_startTime + 57800;
      state.lineAt = m_startTime + 5100;
    }
    auto tank = avere->hateListGetHighest();
    if( !tank )
      return;
    // The gargoyles cast simultaneously from different headings. Keep
    // separate sources so the party can see and dodge every telegraph.
    auto helper = [&]( uint32_t layout, unsigned action, const Entity::CharaPtr& target ) {
      auto actor = spawnParticipant( layout );
      if( !actor || actor->hasAction() )
        return;
      actor->removeFlag( Entity::Invisible );
      actor->face( target->getPos() );
      actor->sendPositionUpdate( now );
      actions.handleTargetedAction( *actor, action, action == 2406 ? actor->getId() : target->getId(), 0, 105 );
    };
    for( const auto& [ id, actor ] : m_bnpcs )
      if( ( actor->getBNpcBaseId() == 3057 || actor->getBNpcBaseId() == 3058 ) &&
          !actor->hasAction() && !actor->hasFlag( Entity::Invisible ) )
        actor->setFlag( Entity::Invisible );
    if( state.lineAt && now >= state.lineAt )
    {
      const auto count = state.weddings >= 2 ? 6u : 3u;
      for( unsigned i = 0; i < count; ++i )
        helper( gargoyles[ ( i + state.weddings ) % 6 ], 2406, tank );
      if( !state.weddings && elapsed < 10000 )
        state.lineAt += 10100;
      else
      {
        state.lineAt = 0;
        if( state.weddings )
          state.eyeAt = now + 10000;
      }
    }
    if( state.eyeAt && now >= state.eyeAt )
    {
      for( unsigned i = 0; i < std::min( 4u, state.weddings + 2 ); ++i )
        helper( vodorigas[ i ], 2407, players[ i % players.size() ] );
      state.eyeAt = 0;
    }

    const auto count = std::min( 9u, 6u + state.weddings );
    if( state.summoned < count && now + 31800 >= state.weddingAt + state.summoned * 2300 )
    {
      if( !state.summoned )
        notice( *m_pTeri, "Stop the grooms-to-be before they reach Edda!" );
      const auto i = state.summoned++;
      auto start = portal( ( i + state.weddings ) % 6 );
      spawnParticipant( grooms[ i ], 0, 0, 0, &start, 0.f, tank );
    }
    for( unsigned i = 0; i < state.summoned; ++i )
    {
      auto groom = getBNpc( grooms[ i ] );
      if( !groom || !groom->isAlive() )
        continue;
      advance( *groom, center, 0.22f, now );
      if( distance( groom->getPos(), center ) <= 3.f )
      {
        actions.handleTargetedAction( *groom, 2646, edda->getId(), 0 );
        dismiss( groom );
        ++state.runes;
        notice( *m_pTeri, "A wedding rune lights up! Red Wedding grows stronger." );
      }
    }
    if( now >= state.weddingAt || state.runes >= 6 )
    {
      actions.handleTargetedAction( *edda, 2402, edda->getId(), 0, 160 + state.runes * 120 );
      for( auto layout : grooms )
        if( auto groom = getBNpc( layout ); groom && groom->isAlive() )
          dismiss( groom );
      ++state.weddings;
      state.weddingAt = now + 52600;
      state.lineAt = now + 10000;
      state.eyeAt = state.summoned = state.runes = 0;
    }
  }
}
