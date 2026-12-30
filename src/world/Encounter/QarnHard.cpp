#include "Encounter.h"
#include "Action/Action.h"
#include "Action/ActionLut.h"
#include "Actor/BNpc.h"
#include "Actor/Player.h"
#include "Manager/ActionMgr.h"
#include "Network/Util/PacketUtil.h"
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
    using Point = Common::Vector3;
    using Flag = Common::StatusEffectFlag;
    constexpr uint32_t debuff = static_cast< uint32_t >( Flag::DebuffCategory ) |
                                static_cast< uint32_t >( Flag::RemoveOnDeath );
    constexpr uint32_t bind = static_cast< uint32_t >( Flag::LockMovement ) |
                              static_cast< uint32_t >( Flag::LockActions );

    void effect( const Entity::BNpcPtr& from, const Entity::CharaPtr& to, unsigned id,
                 unsigned ms, unsigned stacks = 0, bool lock = false )
    {
      to->removeSingleStatusEffectById( id, from->getId() );
      auto status = StatusEffect::make_StatusEffect( id, from, to, ms, 3000 );
      status->setFlag( id == 350 ? static_cast< uint32_t >( Flag::BuffCategory ) : debuff | ( lock ? bind : 0 ) );
      status->setParam( stacks );
      to->addStatusEffect( status );
    }
  }

  struct Encounter::QarnHard
  {
    uint64_t nextTick{}, pike{}, resume{}, sandblast{ 1100 }, storm{ 4800 }, dust{ 12800 };
    uint64_t poolAt{}, poolEnd{}, nextPulse{};
    unsigned phase{}, core{}, cursor{}, wave{}, strikes{};
    Point pool{};
    std::map< uint32_t, uint64_t > sinking;
    std::array< std::weak_ptr< Entity::Chara >, 2 > held;
    uint64_t dash{ 2400 }, circle{ 7200 }, needles{ 12500 };
    uint32_t breakHp{};
    unsigned volleys{};
    bool protectedCast{};
    uint64_t smite{ 5800 }, whisper{}, beam{}, chain{}, curseTick{}, flurry{};
    uint64_t march{ 23000 }, marchStart{}, lastStep{};
    unsigned beams{}, fury{}, marches{};
    std::weak_ptr< Entity::Chara > tether;
    struct Mummy
    {
      uint64_t start{}, step{};
      Point corner{};
      std::set< uint32_t > contacts;
    };
    std::map< uint32_t, Mummy > transformed;
    std::set< uint32_t > touched;
    Action::ActionPtr line;
  };

  bool Encounter::qarnPriority( const Entity::BNpc& actor ) const
  {
    if( actor.getLayoutId() == m_qarnHard->core )
      return true;
    // Focus Emperatriz during the damage check, except while Guardia
    // intercepts attacks. Between casts clear the other cactuars.
    const auto base = actor.getBNpcBaseId();
    return ( base == 3345 || base == 3346 ) && !m_qarnHard->breakHp;
  }

  void Encounter::resetQarnHard()
  {
    for( const auto& held : m_qarnHard->held )
      if( auto member = held.lock() )
        member->removeSingleStatusEffectById( 609 );
    for( auto layout : { 4893332, 4893336, 4893337 } )
      if( auto source = getBNpc( layout ) )
      {
        std::set< Entity::GameObjectPtr > actors;
        for( const auto& [ id, owner ] : m_pTeri->getPlayers() )
        {
          actors.insert( owner );
          OfflineParty::addActionTargets( *owner, actors, false, false );
        }
        for( const auto& actor : actors )
          if( auto player = actor->getAsPlayer() )
            for( auto id : { 567, 602, 603 } )
              player->removeSingleStatusEffectById( id, source->getId() );
        source->removeSingleStatusEffectById( 350, source->getId() );
        source->setInvincibilityType( Common::InvincibilityNone );
        source->removeFlag( Entity::Untargetable | Entity::Invisible );
      }
    m_qarnHard.reset();
  }

  void Encounter::updateQarnHard( uint64_t now )
  {
    const bool first = m_definition.key == "DamagedAdjudicator";
    const bool second = m_definition.key == "SabotenderEmperatriz";
    const bool last = m_definition.key == "VicegerentToTheWarden";
    const bool head = m_definition.key == "FirstHead" || m_definition.key == "SecondHead";
    const bool trap = m_definition.key == "Camptotaur";
    if( !first && !second && !last && !head && !trap )
      return;
    if( !m_qarnHard )
      m_qarnHard = std::make_shared< QarnHard >();
    auto& q = *m_qarnHard;
    if( now < q.nextTick )
      return;
    q.nextTick = now + 100;
    const auto t = now - m_startTime;
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    static const Action::ActionEntry signal{};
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
    if( players.empty() )
      return;
    std::sort( players.begin(), players.end(), []( const auto& a, const auto& b ) { return a->getId() < b->getId(); } );
    if( trap )
    {
      if( t >= q.pike )
      {
        if( auto spikes = spawnParticipant( 70002609 ) )
          actions.handleTargetedAction( *spikes, 2900, spikes->getId(), 0, 100 );
        q.pike = t + 1050;
      }
      return;
    }
    if( head )
    {
      const auto start = m_definition.key == "FirstHead" ? 70002646 : 70002652;
      for( unsigned i = 0; i < 2; ++i )
      {
        auto hand = getBNpc( start + i );
        if( !hand )
          continue;
        if( auto victim = q.held[i].lock() )
        {
          if( !hand->isAlive() )
            victim->removeSingleStatusEffectById( 609, hand->getId() );
        }
        else if( t >= 1400 + 1200 * i && hand->isAlive() )
        {
          auto target = players[( i + 1 ) % players.size()];
          if( actions.handleTargetedAction( *hand, 3035, target->getId(), 0, 0, &signal ) )
          {
            effect( hand, target, 609, 10500, 0, true );
            q.held[i] = target;
          }
        }
      }
      return;
    }

    auto boss = getBNpc( first ? 4893332 : second ? 4893336 : 4893337 );
    if( !boss || !boss->isAlive() )
      return;
    auto tank = boss->hateListGetHighest();
    if( !tank || !tank->isAlive() )
      tank = players.front();
    auto pick = [&]() {
      auto target = players[q.cursor++ % players.size()];
      if( target == tank && players.size() > 1 )
        target = players[q.cursor++ % players.size()];
      return target;
    };
    auto notice = [&]( const std::string& msg ) {
      for( const auto& [ id, player ] : m_pTeri->getPlayers() )
        Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage, msg );
    };
    auto dismiss = [&]( unsigned layout ) {
      if( auto mob = getBNpc( layout ) )
      {
        mob->hateListClear();
        removeBNpc( layout );
        m_pTeri->removeActor( mob );
      }
    };
    auto cast = [&]( unsigned id, const Entity::CharaPtr& target, unsigned potency ) {
      return actions.handleTargetedAction( *boss, id, target->getId(), 0, potency, potency ? nullptr : &signal );
    };

    if( first )
    {
      if( q.poolAt && t >= q.poolAt )
      {
        q.poolAt = 0;
        if( auto sphere = spawnParticipant( 70002608, 0, 0, 0, &q.pool ) )
        {
          sphere->warpTo( q.pool );
          q.poolEnd = t + 20000;
          q.nextPulse = t;
          q.sinking.clear();
        }
      }
      if( q.poolEnd )
      {
        if( t >= q.poolEnd )
        {
          dismiss( 70002608 );
          q.poolEnd = 0;
        }
        else if( auto sphere = getBNpc( 70002608 ) )
        {
          if( t >= q.nextPulse )
          {
            actions.handleTargetedAction( *sphere, 3032, sphere->getId(), 0, 75 );
            q.nextPulse = t + 3100;
          }
          for( const auto& member : players )
          {
            auto& since = q.sinking[member->getId()];
            if( Common::Util::distance( member->getPos(), q.pool ) > 8.f )
            {
              if( since )
                member->removeSingleStatusEffectById( 567, boss->getId() );
              since = 0;
            }
            else if( !since )
            {
              since = t;
              effect( boss, member, 567, 9500 );
            }
            else if( t >= since + 9300 )
              member->takeDamage( member->getHp(), true, boss->getId() );
          }
        }
      }
      // A broken core causes a scripted HP transition. The final exposed
      // body has only 16,958 HP left. Wrong parts never advance a phase.
      if( q.resume )
      {
        if( t < q.resume )
          return;
        for( unsigned i = 0; i < 4; ++i )
          if( auto add = getBNpc( 70002604 + i ); add && add->isAlive() )
            return;
        q.resume = 0;
        boss->removeFlag( Entity::Untargetable | Entity::Invisible | Entity::AutoAttackDisabled );
        q.sandblast = t + 1100;
        q.storm = t + 6000;
        q.dust = t + 12800;
        if( q.phase == 3 )
          boss->setInvincibilityType( Common::InvincibilityNone );
      }
      if( q.phase < 3 && !q.core )
      {
        static const char* hints[] = { "The core shines in the head!", "The core shines in the arm!", "The core shines in the tail!" };
        const auto part = ( q.phase + 1 ) % 3;
        q.core = 70002601 + part;
        boss->setInvincibilityType( Common::InvincibilityIgnoreDamage );
        for( unsigned i = 0; i < 3; ++i )
          if( auto piece = spawnParticipant( 70002601 + i, 0, 0, 0, nullptr, 0.f, tank ) )
            if( piece->getPartParentId() == boss->getId() )
              boss->setPartState( *piece, Entity::BNpc::PartState::Visible );
        notice( hints[part] );
      }
      if( q.core )
      {
        auto core = getBNpc( q.core );
        if( !core || !core->isAlive() )
        {
          q.core = 0;
          if( auto current = boss->getCurrentAction() )
          {
            current->interrupt();
            boss->setCurrentAction( nullptr );
          }
          for( unsigned i = 0; i < 3; ++i )
          {
            if( auto piece = getBNpc( 70002601 + i ); piece && piece->getPartParentId() == boss->getId() )
              boss->setPartState( *piece, Entity::BNpc::PartState::Broken );
            dismiss( 70002601 + i );
          }
          constexpr unsigned hp[] = { 220457, 101749, 16958 };
          boss->setInvincibilityType( Common::InvincibilityNone );
          if( boss->getHp() > hp[q.phase] )
            boss->takeDamage( boss->getHp() - hp[q.phase], true );
          boss->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          boss->setFlag( Entity::Untargetable | Entity::Invisible | Entity::AutoAttackDisabled );
          q.resume = t + 14000;
          for( unsigned i = 0; i < ( q.phase == 1 ? 4u : 3u ); ++i )
            spawnParticipant( 70002604 + i, 0, 0, 0, nullptr, 0.f, tank );
          ++q.phase;
          return;
        }
        for( unsigned i = 0; i < 3; ++i )
          if( auto part = getBNpc( 70002601 + i ); part && part->isAlive() && part->getPartParentId() == boss->getId() )
            part->updatePartPosition( *boss, false );
      }
      if( boss->getCurrentAction() )
        return;
      if( t >= q.storm )
      {
        boss->face( pick()->getPos() );
        if( cast( 2898, boss, 145 ) )
          q.storm = t + 12600;
      }
      else if( t >= q.dust )
      {
        auto target = pick();
        if( cast( 2899, target, 65 ) )
        {
          q.dust = t + 24500;
          q.pool = target->getPos();
          q.poolAt = t + 2400;
          notice( "Move away from the sand sphere!" );
        }
      }
      else if( t >= q.sandblast )
      {
        boss->face( tank->getPos() );
        if( cast( 2897, boss, 115 ) )
          q.sandblast = t + 12500;
      }
      return;
    }
    if( second )
    {
      if( !q.wave || ( q.wave == 1 && t >= 21600 ) || ( q.wave == 2 && t >= 37500 ) )
      {
        if( q.wave < 2 )
          for( unsigned i = 0; i < ( q.wave ? 3u : 2u ); ++i )
            spawnParticipant( 70002610 + i, 0, 0, 0, nullptr, 0.f, tank );
        else
          spawnParticipant( 70002613, 0, 0, 0, nullptr, 0.f, tank );
        ++q.wave;
      }
      if( q.protectedCast )
      {
        if( auto guard = getBNpc( 70002614 ); guard && guard->isAlive() )
          return;
        q.protectedCast = false;
        boss->removeSingleStatusEffectById( 350, boss->getId() );
        boss->setInvincibilityType( Common::InvincibilityNone );
        notice( "Cactguard fades! Attack the emperatriz!" );
      }
      if( q.breakHp )
      {
        auto current = boss->getCurrentAction();
        if( current && current->getId() == 3105 )
        {
          if( boss->getHp() > q.breakHp )
            return;
          current->interrupt();
          boss->setCurrentAction( nullptr );
          notice( "The emperatriz loses her concentration!" );
        }
        q.breakHp = 0;
      }
      if( boss->getCurrentAction() )
        return;
      if( q.volleys < 3 && t >= q.needles && ( !q.volleys || boss->getHpPercent() <= ( q.volleys == 1 ? 70u : 40u ) ) )
      {
        if( !cast( 3105, boss, 1 ) )
          return;
        ++q.volleys;
        q.needles = t + 20000;
        const auto required = boss->getMaxHp() / 20;
        q.breakHp = boss->getHp() > required ? boss->getHp() - required : 1;
        if( q.volleys == 3 )
          if( auto guard = spawnParticipant( 70002614, 0, 0, 0, nullptr, 0.f, tank ) )
          {
            actions.handleTargetedAction( *guard, 3112, boss->getId(), 0, 0, &signal );
            effect( boss, boss, 350, 20000 );
            boss->setInvincibilityType( Common::InvincibilityIgnoreDamage );
            q.protectedCast = true;
          }
        notice( q.protectedCast ? "Defeat the guardia, then interrupt 100,000 Needles!" :
                                  "Attack the emperatriz to interrupt 100,000 Needles!" );
      }
      else if( t >= q.circle )
      {
        auto target = pick();
        auto castArea = Action::make_Action( boss, 3106, 0 );
        castArea->setPos( target->getPos() );
        if( castArea->init( 1 ) && castArea->preCheck() )
        {
          boss->setCurrentAction( castArea );
          castArea->start();
          q.circle = t + ( q.circle == 7200 ? 10800 : 13900 );
        }
      }
      else if( t >= q.dash && cast( 3107, tank, 170 ) )
        q.dash = t + ( q.volleys == 3 ? 6500 : 14000 );
      return;
    }

    auto curse = [&]( const Entity::CharaPtr& target ) {
      if( !target || !target->isAlive() || target->hasStatusEffect( 603 ) )
        return;
      auto previous = target->getStatusEffectById( 602 );
      const auto stacks = previous ? previous->getParam() + 1 : 1;
      if( stacks < 4 )
        effect( boss, target, 602, 60000, stacks );
      else
      {
        target->removeSingleStatusEffectById( 602, boss->getId() );
        effect( boss, target, 603, 13000, 0, true );
        auto& mummy = q.transformed[target->getId()];
        mummy.start = t;
        // The four sarcophagi are at the corners, about 15 yalms
        // either side of the centre on both axes.
        mummy.corner = { target->getPos().x < m_position.x ? -15.f : 15.f, 0,
                         target->getPos().z < m_position.z ? -15.f : 15.f };
        notice( "The curse has turned a party member into a mummy!" );
      }
    };
    for( const auto& member : players )
    {
      auto it = q.transformed.find( member->getId() );
      if( it == q.transformed.end() )
        continue;
      auto& mummy = it->second;
      const auto elapsed = t - mummy.start;
      if( elapsed >= 13000 || !member->hasStatusEffect( 603 ) )
      {
        q.transformed.erase( it );
        continue;
      }
      if( t < mummy.step )
        continue;
      // Hold briefly in the coffin, then cross the room. One transformed
      // player can pass the curse to each party member once per crossing.
      const float path = elapsed < 2000 ? 0.f : std::min( 1.f, ( elapsed - 2000 ) / 10500.f );
      const auto pos = m_position + mummy.corner * ( 1.f - path * 2.f );
      member->face( m_position - mummy.corner );
      member->setPos( pos, true, true );
      mummy.step = t + ( elapsed < 2000 ? 2000 : 500 );
      for( const auto& other : players )
        if( other != member && Common::Util::distance( other->getPos(), pos ) < 2.f &&
            mummy.contacts.insert( other->getId() ).second )
          curse( other );
    }
    if( q.line && q.line != boss->getCurrentAction() )
    {
      if( !q.line->isInterrupted() )
        for( const auto& member : q.line->getHitCharas() )
          if( member && member->isPlayer() )
            curse( member );
      q.line.reset();
    }
    // Marchers cross the chamber from alternating sides. A collision counts
    // once per wave regardless of the number of server ticks spent inside.
    if( t >= q.march )
    {
      q.marchStart = t;
      q.march = t + 23700;
      q.touched.clear();
      ++q.marches;
      notice( "Mummies emerge from the sarcophagi!" );
    }
    if( q.marchStart && t >= q.lastStep )
    {
      q.lastStep = t + 250;
      const auto age = t - q.marchStart;
      const float along = ( -16.f + age * 0.004f ) * ( q.marches % 4 < 2 ? 1.f : -1.f );
      for( unsigned i = 0; i < 3; ++i )
      {
        if( age >= 8000 )
        {
          dismiss( 70002620 + i );
          continue;
        }
        const float lane = static_cast< float >( i ) * 7.f - 7.f + ( q.marches % 3 - 1.f ) * 2.f;
        const auto pos = m_position + ( q.marches % 2 ? Point{ along, 0, lane } : Point{ lane, 0, along } );
        auto mummy = getBNpc( 70002620 + i );
        if( !mummy )
          mummy = spawnParticipant( 70002620 + i, 0, 0, 0, &pos );
        if( !mummy )
          continue;
        mummy->setPos( pos, true );
        for( const auto& player : players )
          if( Common::Util::distance( player->getPos(), pos ) < 1.8f && q.touched.insert( player->getId() ).second )
            curse( player );
      }
      if( age >= 8000 )
        q.marchStart = 0;
    }
    if( auto target = q.tether.lock() )
    {
      if( !target->isAlive() || boss->hasStatusEffectByFlag( Flag::LockActions ) || target->hasStatusEffect( 603 ) )
        q.tether.reset();
      else if( t >= q.curseTick )
      {
        curse( target );
        q.curseTick = t + 3500;
        if( ++q.strikes >= 4 )
          q.tether.reset();
      }
    }
    if( !q.whisper && boss->getHpPercent() <= 51 )
      q.whisper = t;
    if( boss->getCurrentAction() )
      return;
    if( q.beams && t >= q.beam )
    {
      boss->face( pick()->getPos() );
      if( cast( 3110, boss, 190 ) )
      {
        q.line = boss->getCurrentAction();
        --q.beams;
        q.beam = t + 6300;
      }
    }
    else if( q.whisper && t >= q.whisper && cast( 3116, boss, 0 ) )
    {
      q.beams = q.chain ? 3 : 1;
      q.beam = t + 2000;
      if( !q.chain )
      {
        q.chain = t + 40200;
        q.whisper = t + 16600;
      }
      else
        q.whisper = t + 64700;
    }
    else if( q.chain && t >= q.chain )
    {
      auto target = pick();
      if( cast( 3161, target, 0 ) )
      {
        q.tether = target;
        q.curseTick = t + 3400;
        q.strikes = 0;
        q.flurry = t + 3700;
        q.fury = 4;
        q.chain = t + 64500;
        notice( "Stun the vicegerent to break Chains of Malison!" );
      }
    }
    else if( q.fury && t >= q.flurry )
    {
      if( cast( 3109, tank, 135 ) )
      {
        --q.fury;
        q.flurry = t + 8100;
        q.smite = t + 5500;
      }
    }
    else if( !q.fury && !q.beams && t >= q.smite && cast( 3108, tank, 205 ) )
      q.smite = t + ( t < 10000 ? 10500 : 11600 );
  }
}
