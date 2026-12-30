#include "TestSuites.h"
#include "SimulationClock.h"
#include <Network/PacketWrappers/ActorCastPacket.h>
#include <Network/PacketWrappers/DefeatPacket.h>
#include <Network/PacketWrappers/StatusLossPacket.h>
#include <Network/PacketContainer.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <nlohmann/json.hpp>
#include <Exd/ExdData.h>
#include <Logging/Logger.h>
#include <Random/RNGMgr.h>
#include <Service.h>
#include <Util/Util.h>
#include "Action/Action.h"
#include "Action/AdditionalActions.h"
#include "Action/Job/Astrologian.h"
#include "Action/ActionResult.h"
#include "Action/ActionResultBuilder.h"
#include "Action/NpcTiming.h"
#include "AI/EnemySkills.h"
#include "Task/ActionIntegrityTask.h"
#include "Action/CommonAction.h"
#include "Action/Job/Traits.h"
#include "Action/Job/Arcanist.h"
#include "Action/Job/Dragoon.h"
#include "Action/Job/Monk.h"
#include "Action/Job/Ninja.h"
#include "SimulationClock.h"
#include "Script/ScriptMgr.h"
#include "StatusEffect/StatusEffect.h"
#include "Action/Resurrection.h"
#include "Actor/BNpc.h"
#include "Actor/EventObject.h"
#include "Actor/Player.h"
#include "Manager/TaskMgr.h"
#include "Manager/ActionMgr.h"
#include "Math/CalcStats.h"
#include <Network/PacketWrappers/EffectPacket.h>
#include <Network/PacketWrappers/EffectPacket1.h>

using namespace Sapphire;
using namespace Sapphire::World;

namespace
{
  // Force either end of a probability roll on the cast's private copy of the action data.
  class TestAction : public Action::Action
  {
  public:
    using Action::Action;
    using Action::checkCast;
    const auto& entry() const { return m_lutEntry; }
    uint32_t recast() const { return m_recastTimeMs; }

    bool setChance( uint8_t chance )
    {
      if( m_lutEntry.statuses.caster.size() != 1 || m_lutEntry.statuses.caster.front().chance != 50 )
        return false;
      m_lutEntry.statuses.caster.front().chance = chance;
      return true;
    }
  };

  // Keep the random stream reproducible without replacing the production proc logic.
  bool selectTraitRoll( int wanted )
  {
    auto& random = Common::Service< Common::Random::RNGMgr >::ref();
    auto engine = random.getRNGEngine();
    for( int i = 0; i < 4096; ++i )
    {
      const auto before = *engine;
      if( random.getRandGenerator< int >( 1, 100 ).next() == wanted )
      {
        *engine = before;
        return true;
      }
    }
    return false;
  }

  bool testHealingPackets()
  {
    using namespace Network::Packets::WorldPackets::Server;
    Entity::CharaPtr caster = Entity::make_Player(), ally = Entity::make_Player();
    caster->setId( 0x10000001 );
    ally->setId( 0x10000002 );

    for( auto type : { Common::TypeRecoverHp, Common::TypeCriticalRecoverHp } )
    {
      auto direct = [ type ]( const Common::CalcResult& row, int amount ) {
        const auto& heal = row.CalcResultTg[ 0 ];
        return heal.Type == type && !heal.Arg0 && !heal.Arg1 && !heal.Flag && heal.Value == amount &&
               !row.CalcResultCt[ 0 ].Type;
      };

      // Cure, Physick, Benefic and Second Wind.
      for( auto id : { 120, 190, 3594, 57 } )
      {
        for( auto target : { caster, ally } )
        {
          if( id == 57 && target != caster )
            continue;
          Action::ActionResultBuilder builder( caster, id, 1.f, 42, 17 );
          builder.heal( target, target, 100, type );
          auto packet = std::dynamic_pointer_cast< EffectPacket1 >( builder.createActionResultPacket( { target } ) );
          caster->invalidatePendingImpacts();
          if( !packet || packet->data().Target != target->getId() || !direct( packet->data().CalcResult, 100 ) )
            return false;
        }
      }

      // Each Medica recipient has a separate row, including the caster.
      Action::ActionResultBuilder area( caster, 124, 1.f, 42, 17 );
      area.heal( caster, caster, 80, type );
      area.heal( ally, ally, 90, type );
      auto packet = std::dynamic_pointer_cast< EffectPacket >( area.createActionResultPacket( { caster, ally } ) );
      caster->invalidatePendingImpacts();
      if( !packet || packet->data().TargetCount != 2 )
        return false;
      const auto& data = packet->data();
      const auto self = data.Target[ 0 ] == caster->getId() ? 0 : 1;
      if( data.Target[ self ] != caster->getId() || data.Target[ 1 - self ] != ally->getId() ||
          !direct( data.CalcResult[ self ], 80 ) || !direct( data.CalcResult[ 1 - self ], 90 ) )
        return false;
    }

    // Explicit recovery attached to an attack stays on the caster.
    Action::ActionResultBuilder drain( caster, 119, 1.f, 42, 17 );
    drain.damage( ally, ally, 60 );
    drain.heal( ally, caster, 30, Common::TypeRecoverHp, Common::ActionResultFlag::EffectOnSource );
    drain.restoreMP( ally, caster, 10, Common::ActionResultFlag::EffectOnSource );
    auto packet = std::dynamic_pointer_cast< EffectPacket1 >( drain.createActionResultPacket( { ally } ) );
    caster->invalidatePendingImpacts();
    if( !packet )
      return false;
    const auto& row = packet->data().CalcResult;
    return row.CalcResultTg[ 0 ].Type == Common::TypeDamageHp && row.CalcResultTg[ 0 ].Arg0 == 5 &&
           row.CalcResultCt[ 0 ].Type == Common::TypeRecoverHp && row.CalcResultCt[ 0 ].Arg0 == 5 &&
           row.CalcResultCt[ 0 ].Flag == 0x80 && row.CalcResultCt[ 0 ].Value == 30 &&
           row.CalcResultCt[ 1 ].Type == Common::TypeRecoverMp && row.CalcResultCt[ 1 ].Value == 10;
  }

  bool testEffectPacketWire()
  {
    using namespace Network::Packets;
    using namespace Network::Packets::WorldPackets::Server;
    constexpr uint32_t caster = 0x10000011, target = 0x40000012;
    auto single = makeEffectPacket1( caster, target, 75 );
    single->setRequestId( 0xabcdef12 );
    Common::CalcResultParam combo{};
    combo.Type = Common::TypeCombo;
    combo.Value = 75;
    combo.Flag = static_cast< uint8_t >( Common::ActionResultFlag::EffectOnSource );
    single->addSourceEffect( combo );

    auto area = makeEffectPacket( caster, target, 86 );
    area->setRequestId( 0x7654fedc );
    for( uint32_t i = 0; i < 16; ++i )
      area->addTargetEffect( {}, target + i );
    auto loss = makeStatusLoss( caster, 50, 30, caster );

    PacketContainer container;
    container.addPacket( single );
    container.addPacket( area );
    container.addPacket( loss );
    std::vector< uint8_t > wire;
    container.fillSendBuffer( wire );

    // The 3.3 client expects the next segment immediately after each fixed-size result.
    constexpr size_t first = sizeof( FFXIVARR_PACKET_HEADER );
    constexpr size_t second = first + 144, feedback = second + 1232;
    constexpr size_t payload = sizeof( FFXIVARR_PACKET_SEGMENT_HEADER ) + sizeof( FFXIVARR_IPC_HEADER );
    if( wire.size() != feedback + loss->getAlignedSize() )
      return false;
    auto word = [&]( size_t offset ) {
      uint32_t value;
      std::memcpy( &value, wire.data() + offset, sizeof( value ) );
      return value;
    };
    constexpr size_t comboOffset = first + payload + offsetof( FFXIVIpcActionResult1, CalcResult ) +
                                   offsetof( Common::CalcResult, CalcResultCt );
    return word( first ) == 144 && word( second ) == 1232 &&
           word( first + payload + 16 ) == 0xabcdef12 && word( second + payload + 16 ) == 0x7654fedc &&
           std::memcmp( wire.data() + comboOffset, &combo, sizeof( combo ) ) == 0 &&
           word( second + payload + offsetof( FFXIVIpcActionResult, Target ) + 15 * sizeof( uint64_t ) ) == target + 15 &&
           word( feedback ) == loss->getAlignedSize() && word( feedback + payload + 4 ) == 50;
  }

  bool testTraitEffects( Entity::Player& player, Entity::BNpc& enemy )
  {
    using Common::ClassJob;
    using Common::ParamModifier;
    const auto original = player.getClass();
    const auto sync = player.getLevelSync();
    const auto hp = player.getHp(), mp = player.getMp();
    const auto tp = player.getTp();
    const auto beforeCombat = player.isInCombat();
    const auto oldPos = enemy.getPos();
    const auto combo = player.getLastComboActionId();
    auto engine = Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine();
    const auto saved = *engine;
    engine->seed( 330018 );
    Tests::SimulationClock::Scope timer( Common::Util::getTimeMs() + 200000 );
    enemy.setPos( player.getPos() + Common::Vector3{ 0.f, 0.f, 1.f }, false );
    const auto fail = [&]( int line ) {
      Logger::error( "Trait check failed at line {}, job {}, level {}", line, static_cast< int >( player.getClass() ),
                     player.getEffectiveLevel() );
      return false;
    };
    const auto impact = [] {
      const auto now = Common::Util::getTimeMs();
      auto& tasks = Common::Service< Manager::TaskMgr >::ref();
      tasks.update( now );
      tasks.update( now + 301 );
    };
    const auto cast = [&]( uint16_t id, bool hostile = false ) {
      enemy.resetHp();
      TestAction skill( player.getAsChara(), id, 0 );
      skill.setTargetId( hostile ? enemy.getId() : player.getId() );
      if( !skill.init() ) return false;
      skill.buildActionResults();
      impact();
      return !skill.isInterrupted();
    };
    const auto duration = []( Entity::Chara& actor, uint16_t id ) {
      const auto effect = actor.getStatusEffectById( id );
      return effect ? effect->getDuration() : 0u;
    };
    const auto cap = [&]( int level ) {
      player.setLevelSync( level );
      player.calculateStats();
      player.resetHp();
      player.resetMp();
      player.setTp( 1000 );
    };
    auto source = player.getAsChara();
    auto foe = enemy.getAsChara();
    // Flash must skip scenery while still hitting the adjacent enemy.
    auto doorway = Entity::make_EventObject( 0x40000070, 2002737, 0, 0, 0, player.getPos(), 0.f, "entrance", 0 );
    player.addInRangeActor( doorway );
    for( auto job : { ClassJob::Gladiator, ClassJob::Paladin, ClassJob::Marauder, ClassJob::Warrior } )
    {
      player.setClassJob( job );
      const auto previous = player.getLevel();
      player.setLevel( 60 );
      const bool gla = job == ClassJob::Gladiator || job == ClassJob::Paladin;
      for( auto level : { 19, 20 } )
      {
        cap( level );
        const auto hate = enemy.hateListGetValue( source );
        if( !cast( 14 ) || enemy.getHp() != enemy.getMaxHp() || enemy.hateListGetValue( source ) <= hate ||
            duration( enemy, 15 ) != ( gla && level == 20 ? 12000 : 0 ) ) return fail( __LINE__ );
        enemy.removeSingleStatusEffectById( 15 );
        if( gla && level == 20 )
        {
          enemy.setPos( player.getPos() + Common::Vector3{ 0.f, 0.f, 8.f }, false );
          const auto outside = enemy.hateListGetValue( source );
          if( !cast( 14 ) || enemy.hasStatusEffect( 15 ) || enemy.hateListGetValue( source ) != outside )
            return fail( __LINE__ );
          enemy.setPos( player.getPos() + Common::Vector3{ 0.f, 0.f, 1.f }, false );
        }
        if( !cast( 34 ) || duration( player, 84 ) != ( !gla && level == 20 ? 30000 : 15000 ) )
          return fail( __LINE__ );
        for( auto id : { 7, 141 } )
        {
          player.setHp( 1 );
          enemy.resetHp();
          Action::ActionResultBuilder hit( source, id, 1.f, 0, 0 );
          hit.damage( source, foe, 100, Common::TypeDamageHp );
          hit.sendActionResults( { foe } );
          impact();
          if( player.getHp() != ( id == 7 ? 26 : 1 ) ) return fail( __LINE__ );
        }
        player.removeSingleStatusEffectById( 84 );
      }
      for( auto level : { 31, 32 } )
      {
        cap( level );
        if( !cast( 12 ) || duration( player, 72 ) != 20000 ||
            std::abs( player.getModifier( ParamModifier::HealingMagicRecoveryPercent ) -
            ( gla && level == 32 ? 1.30f : 1.20f ) ) > 0.001f ) return fail( __LINE__ );
        player.removeSingleStatusEffectById( 72 );
      }
      const int threshold = gla ? 36 : 32;
      for( auto level : { threshold - 1, threshold } )
      {
        timer.advance( 60001 ); // Clear the previous attack's diminishing returns.
        cap( level );
        if( !cast( gla ? 16 : 39, true ) || duration( enemy, 2 ) != ( level < threshold ? 3000 : gla ? 6000 : 5000 ) ||
            !enemy.hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) ) return fail( __LINE__ );
        enemy.removeSingleStatusEffectById( 2 );
      }
      player.setLevelSync( 0 );
      player.setLevel( previous );
    }
    player.removeInRangeActor( *doorway );
    Logger::info( "Flash, Convalescence, Shield Bash, Bloodshower and Brutal Swing trait impacts passed" );

    for( auto job : { ClassJob::Lancer, ClassJob::Dragoon, ClassJob::Bard } )
    {
      player.setClassJob( job );
      const auto previous = player.getLevel();
      player.setLevel( 60 );
      const bool native = job != ClassJob::Bard;
      for( auto level : { 13, 14 } )
      {
        cap( level );
        if( !cast( 76, true ) || duration( enemy, 9 ) != ( native && level == 14 ? 20000 : 10000 ) )
          return fail( __LINE__ );
        enemy.removeSingleStatusEffectById( 9 );
      }
      for( auto level : { 19, 20 } )
      {
        cap( level );
        if( !cast( 77 ) || duration( player, 114 ) != 20000 ||
            std::abs( player.getModifier( ParamModifier::ParryPercent ) - ( native && level == 20 ? 1.8f : 1.4f ) ) > 0.001f )
          return fail( __LINE__ );
        player.removeSingleStatusEffectById( 114 );
      }
      if( native )
      {
        for( auto level : { 27, 28, 31, 32 } )
        {
          cap( level );
          TestAction leg( source, 82, 0 ), surge( source, 83, 0 );
          if( !leg.init() || !surge.init() || leg.recast() != ( level < 28 ? 30000 : 20000 ) ||
              surge.recast() != ( level < 32 ? 90000 : 50000 ) ) return fail( __LINE__ );
        }
        for( auto level : { 39, 40 } )
        {
          cap( level );
          if( !cast( 79, true ) || duration( player, 115 ) != ( level < 40 ? 12000 : 24000 ) ||
              std::abs( player.getModifier( ParamModifier::DamageDealtPercent ) - 1.15f ) > 0.001f )
            return fail( __LINE__ );
          player.removeSingleStatusEffectById( 115 );
        }
        for( auto level : { 47, 48 } )
        {
          cap( level );
          player.setLastComboActionId( 0 );
          if( !cast( 87, true ) || enemy.hasStatusEffect( 121 ) ) return fail( __LINE__ );
          player.setLastComboActionId( 81 );
          if( !cast( 87, true ) || duration( enemy, 121 ) != ( level < 48 ? 20000 : 30000 ) ||
              std::abs( enemy.getModifier( ParamModifier::PiercingResistancePercent ) - 0.9f ) > 0.001f )
            return fail( __LINE__ );
          enemy.removeSingleStatusEffectById( 121 );
        }
      }
      player.setLevelSync( 0 );
      player.setLevel( previous );
    }
    player.setLastComboActionId( combo );
    Logger::info( "Feint, Flurry, Leg Sweep, Life Surge, Heavy Thrust and Disembowel trait boundaries passed" );

    for( auto job : { ClassJob::Archer, ClassJob::Bard } )
    {
      player.setClassJob( job );
      const auto previous = player.getLevel();
      player.setLevel( 60 );
      for( auto level : { 7, 8 } )
      {
        cap( level );
        for( auto roll : { 21, 20 } )
        {
          // Call the registered hit hook after target selection so the damage roll
          // cannot consume the random draw intended for Heavier Shot.
          TestAction heavy( source, 97, 0 );
          heavy.setTargetId( enemy.getId() );
          if( !heavy.init() || !selectTraitRoll( roll ) ) return fail( __LINE__ );
          auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
          scripts.onAfterBuildEffect( heavy );
          heavy.getActionResultBuilder()->sendActionResults( {} );
          impact();
          if( player.hasStatusEffect( 122 ) || !selectTraitRoll( roll ) ) return fail( __LINE__ );
          heavy.getHitCharas().push_back( foe );
          scripts.onAfterBuildEffect( heavy );
          heavy.getActionResultBuilder()->sendActionResults( { foe } );
          impact();
          if( duration( player, 122 ) != ( level == 8 && roll == 20 ? 10000 : 0 ) ) return fail( __LINE__ );
        }
      }
      // Exercise the entire Heavy Shot path as well as the exact roll boundary.
      player.removeSingleStatusEffectById( 122 );
      engine->seed( 9708 );
      for( int attempt = 0; attempt < 64 && !player.hasStatusEffect( 122 ); ++attempt )
        if( !cast( 97, true ) ) return fail( __LINE__ );
      if( duration( player, 122 ) != 10000 ) return fail( __LINE__ );
      TestAction straight( source, 98, 0 );
      straight.setTargetId( enemy.getId() );
      if( !straight.init() ) return fail( __LINE__ );
      const auto before = *engine;
      const auto critical = straight.calcDamage( 140, true );
      *engine = before;
      if( critical.second != Common::TypeCriticalDamageHp || !cast( 98, true ) || player.hasStatusEffect( 122 ) ||
          enemy.getMaxHp() - enemy.getHp() != critical.first ) return fail( __LINE__ );
      player.removeSingleStatusEffectById( 130 );
      for( auto level : { 23, 24 } )
      {
        cap( level );
        if( !cast( 100, true ) || duration( enemy, 124 ) != ( level == 23 ? 9000 : 18000 ) ) return fail( __LINE__ );
        const auto initial = enemy.getHp();
        enemy.getStatusEffectById( 124 )->onTick();
        if( enemy.getHp() >= initial ) return fail( __LINE__ );
        enemy.removeSingleStatusEffectById( 124 );
      }
      player.setLevelSync( 0 );
      player.setLevel( previous );
    }
    Logger::info( "Heavier Shot roll, critical consumption and Venomous Bite duration and tick passed" );

    auto fallen = Entity::make_Player();
    fallen->setId( 0x10000070 );
    // Applying Pending Raise recalculates the recipient's equipment and base stats.
    fallen->initInventory();
    fallen->setLookAt( Common::CharaLook::Race, 1 );
    fallen->setLookAt( Common::CharaLook::Tribe, 1 );
    fallen->setClassJob( ClassJob::Gladiator );
    fallen->setLevel( 30 );
    fallen->calculateStats();
    fallen->setTerritoryId( player.getTerritoryId() );
    fallen->setPos( player.getPos(), false );
    fallen->setHp( 0 );
    fallen->setStatus( Common::ActorStatus::Dead );
    player.addInRangeActor( fallen );
    player.removeCondition( Common::PlayerCondition::InCombat );
    player.setClassJob( ClassJob::Conjurer );
    const auto cnjLevel = player.getLevel();
    player.setLevel( 11 );
    const auto raise = Action::Resurrection::Raise;
    for( auto job : { ClassJob::Paladin, ClassJob::Arcanist } )
    {
      player.setClassJob( job );
      const auto previous = player.getLevel();
      const auto slots = player.getBorrowAction();
      player.getBorrowAction().fill( 0 );
      player.setLevel( 60 );
      cap( 60 );
      const auto native = job == ClassJob::Arcanist ? Action::Resurrection::Resurrect : 0;
      TestAction spell( source, raise, 0 );
      spell.setTargetId( fallen->getId() );
      if( !spell.init() || spell.checkCast() || Action::Resurrection::getSpell( player ) != native )
        return fail( __LINE__ );
      if( job == ClassJob::Paladin )
      {
        if( Action::AdditionalActions::update( player, 0, 0, raise ) ) return fail( __LINE__ );
        player.setClassJob( ClassJob::Conjurer );
        player.setLevel( 12 );
        player.setClassJob( job );
      }
      if( !Action::AdditionalActions::update( player, 0, 0, raise ) || !spell.preCheck() ||
          Action::Resurrection::getSpell( player ) != ( native ? native : raise ) ) return fail( __LINE__ );
      // Level 1 still allows a class's first slot, but no job slots.
      cap( 1 );
      if( spell.checkCast() != ( job == ClassJob::Arcanist ) ) return fail( __LINE__ );
      cap( 60 );
      if( !Action::AdditionalActions::update( player, 1, 0, 1 ) ) return fail( __LINE__ );
      cap( 1 );
      if( spell.checkCast() ) return fail( __LINE__ );
      cap( 60 );
      if( !spell.checkCast() ) return fail( __LINE__ );
      spell.buildActionResults();
      // Entering combat before impact must not turn borrowed Raise into Resurrection.
      player.setCondition( Common::PlayerCondition::InCombat );
      impact();
      if( spell.checkCast() || fallen->hasStatusEffect( Action::Resurrection::PendingRaise ) ||
          Action::Resurrection::getSpell( player ) != native ) return fail( __LINE__ );
      player.removeCondition( Common::PlayerCondition::InCombat );
      TestAction retry( source, raise, 0 );
      retry.setTargetId( fallen->getId() );
      if( !retry.init() || !retry.preCheck() ) return fail( __LINE__ );
      retry.buildActionResults();
      impact();
      if( !fallen->hasStatusEffect( Action::Resurrection::PendingRaise ) || retry.checkCast() )
        return fail( __LINE__ );
      fallen->removeSingleStatusEffectById( Action::Resurrection::PendingRaise );
      if( !Action::AdditionalActions::update( player, 0, 1, 0 ) || retry.checkCast() ) return fail( __LINE__ );
      player.getBorrowAction() = slots;
      player.setLevelSync( 0 );
      player.setLevel( previous );
    }
    player.removeInRangeActor( *fallen );
    player.setClassJob( ClassJob::Conjurer );
    player.setLevel( cnjLevel );
    Logger::info( "Borrowed Raise slot, sync, combat and revival offer passed" );
    for( auto job : { ClassJob::Conjurer, ClassJob::Whitemage } )
    {
      player.setClassJob( job );
      const auto previous = player.getLevel();
      player.setLevel( 60 );
      for( auto level : { 27, 28 } )
      {
        cap( level );
        player.removeCondition( Common::PlayerCondition::InCombat );
        if( Action::Resurrection::getSpell( player ) != 125 || !Action::Resurrection::canTarget( player, *fallen ) )
          return fail( __LINE__ );
        player.setCondition( Common::PlayerCondition::InCombat );
        if( Action::Resurrection::getSpell( player ) != ( level == 28 ? 125 : 0 ) ||
            Action::Resurrection::canTarget( player, *fallen ) != ( level == 28 ) ) return fail( __LINE__ );
      }
      for( auto level : { 47, 48 } )
      {
        cap( level );
        const auto potency = level == 48 ? 80 : 60;
        if( !cast( 130 ) || duration( player, 154 ) != 15000 ) return fail( __LINE__ );
        auto shroud = player.getStatusEffectById( 154 );
        player.setMp( 0 );
        shroud->onTick();
        if( shroud->getTickEffect().second != potency ||
            player.getMp() != Math::CalcStats::calcMpRefresh( potency, level ) ) return fail( __LINE__ );
        player.removeSingleStatusEffectById( 154 );
      }
      player.setLevelSync( 0 );
      player.setLevel( previous );
    }
    if( !beforeCombat ) player.removeCondition( Common::PlayerCondition::InCombat );
    for( auto job : { ClassJob::Thaumaturge, ClassJob::Blackmage, ClassJob::Whitemage } )
    {
      player.setClassJob( job );
      const auto previous = player.getLevel();
      player.setLevel( 60 );
      for( auto level : { 15, 16 } )
      {
        cap( level );
        for( auto roll : { 15, 16 } )
        {
          TestAction surecast( source, 143, 0 );
          surecast.setTargetId( player.getId() );
          if( !surecast.init() || !selectTraitRoll( roll ) ) return fail( __LINE__ );
          const auto group = surecast.getActionData()->data().RecastGroup;
          if( !group ) return fail( __LINE__ );
          player.setRecastGroup( group - 1, 0.f );
          surecast.start();
          impact();
          const bool reset = job != ClassJob::Whitemage && level == 16 && roll == 15;
          if( duration( player, 160 ) != 10000 || surecast.recast() != ( reset ? 0 : 30000 ) ||
              player.getRecastGroup( group - 1 ) != ( reset ? 0.f : 30.f ) ) return fail( __LINE__ );
          player.removeSingleStatusEffectById( 160 );
          player.setRecastGroup( group - 1, 0.f );
        }
      }
      player.setLevelSync( 0 );
      player.setLevel( previous );
    }
    Logger::info( "Enhanced Raise combat gate, Shroud refresh and Surecast recast roll passed" );
    player.setClassJob( original );
    player.setLevelSync( sync );
    player.calculateStats();
    player.setHp( hp );
    player.setMp( mp );
    player.setTp( tp );
    enemy.setPos( oldPos, false );
    enemy.resetHp();
    *engine = saved;
    return true;
  }

  bool testSharedStatTraits()
  {
    using Common::BaseParam;
    using Common::ClassJob;
    using Math::CalcStats;
    auto player = Entity::make_Player();
    player->initInventory();
    player->setLookAt( Common::CharaLook::Race, 1 );
    player->setLookAt( Common::CharaLook::Tribe, 1 );
    auto& exd = Common::Service< Data::ExdData >::ref();
    const auto tribe = exd.getRow< Excel::Tribe >( 1 );
    for( auto job : { ClassJob::Gladiator, ClassJob::Paladin, ClassJob::Marauder, ClassJob::Warrior,
                     ClassJob::Lancer, ClassJob::Dragoon, ClassJob::Conjurer, ClassJob::Whitemage,
                     ClassJob::Arcanist, ClassJob::Summoner, ClassJob::Scholar } )
    {
      player->setClassJob( job );
      player->setLevel( 60 );
      auto info = exd.getRow< Excel::ClassJob >( static_cast< uint8_t >( job ) );
      const bool healer = job == ClassJob::Conjurer || job == ClassJob::Whitemage;
      const bool arcanist = job == ClassJob::Arcanist || job == ClassJob::Summoner || job == ClassJob::Scholar;
      const bool lancer = job == ClassJob::Lancer || job == ClassJob::Dragoon;
      for( auto cap : { 7, 8, 13, 14, 15, 16, 19, 20, 23, 24, 31, 32, 39, 40, 0 } )
      {
        player->setLevelSync( cap );
        player->calculateStats();
        const auto level = cap ? cap : 60;
        const auto base = CalcStats::calculateBaseStat( *player );
        const auto extra = [&]( BaseParam stat, int scale, int racial ) {
          return int( player->getStatValue( stat ) ) - int( base * ( scale / 100.f ) ) - racial;
        };
        const int physical = level >= 24 ? 12 : level >= 16 ? 6 : level >= 8 ? 2 : 0;
        const int mind = level >= 24 ? 12 : level >= 14 ? 6 : level >= 8 ? 2 : 0;
        const int intelligence = level >= 32 ? 12 : level >= 16 ? 6 : level >= 14 ? 2 : 0;
        if( extra( BaseParam::Vitality, info->data().VIT, tribe->data().VIT ) != ( !lancer && !arcanist && !healer ? physical : 0 ) ||
            extra( BaseParam::Strength, info->data().STR, tribe->data().STR ) != ( lancer ? physical : 0 ) ||
            extra( BaseParam::Mind, info->data().MND, tribe->data().MND ) != ( healer ? mind : 0 ) ||
            extra( BaseParam::Intelligence, info->data().INT_, tribe->data().INT_ ) != ( arcanist ? intelligence : 0 ) )
        {
          Logger::error( "Attribute trait regression on job {} at level {}", static_cast< int >( job ), level );
          return false;
        }
        if( cap != 19 && cap != 20 && cap != 39 && cap != 40 ) continue;

        // Normalize power, determination and weapon damage so 10000 potency
        // gives 10000 before traits, critical hits and the +/-5% random roll.
        player->setStatValue( BaseParam::AttackMagicPotency, static_cast< uint32_t >( base ) );
        player->setStatValue( BaseParam::HealingMagicPotency, static_cast< uint32_t >( base ) );
        const float weapon = 100.f - CalcStats::weaponDamage( *player, BaseParam::Intelligence, 0.f );
        const float wand = 100.f - CalcStats::weaponDamage( *player, BaseParam::Mind, 0.f );
        auto hit = CalcStats::calcActionDamage( *player, 10000, BaseParam::Intelligence, weapon, 0, false, false );
        auto cure = CalcStats::calcActionHealing( *player, 10000, wand );
        const float expected = !( healer || arcanist ) || level < 20 ? 10000.f : level < 40 ? 11000.f : 13000.f;
        const float heal = cure.second == Common::TypeCriticalRecoverHp ? cure.first / CalcStats::criticalHitBonus( *player ) : cure.first;
        if( std::abs( hit.first - expected ) > expected * 0.05f + 1.f ||
            std::abs( heal - expected ) > expected * 0.05f + 1.f )
        {
          Logger::error( "Maim and Mend job {} at {} expected {}, damage {}, heal {}", static_cast< int >( job ),
                         level, expected, hit.first, heal );
          return false;
        }
      }
    }
    Logger::info( "Shared attribute tiers and Maim and Mend direct damage and healing passed" );
    return true;
  }

  bool testSharedSkills( Entity::Player& player, Entity::BNpc& enemy )
  {
    using Common::ClassJob;
    using Common::ParamModifier;
    const auto original = player.getClass();
    const auto sync = player.getLevelSync();
    const auto tp = player.getTp();
    const auto hp = player.getHp();
    const auto mp = player.getMp();
    const auto fail = []( int line ) {
      Logger::error( "Shared action regression at line {}", line );
      return false;
    };
    auto impact = [] {
      auto& tasks = Common::Service< Manager::TaskMgr >::ref();
      const auto now = Common::Util::getTimeMs();
      tasks.update( now );
      tasks.update( now + 301 );
    };
    auto self = [&]( uint16_t id ) {
      TestAction skill( player.getAsChara(), id, 0 );
      skill.setTargetId( player.getId() );
      if( !skill.init() )
        return false;
      skill.buildActionResults();
      impact();
      return !skill.isInterrupted();
    };
    for( auto job : { ClassJob::Lancer, ClassJob::Dragoon, ClassJob::Monk } )
    {
      player.setClassJob( job );
      const auto previous = player.getLevel();
      player.setLevel( 60 );
      const bool native = job != ClassJob::Monk;
      for( const auto cap : { 35, 36, 43, 44, 48 } )
      {
        player.setLevelSync( cap );
        player.setTp( 100 );
        if( !self( 80 ) || player.getTp() != ( native && cap >= 36 ? 600 : 500 ) ||
            !self( 80 ) || player.getTp() != ( native && cap >= 36 ? 1000 : 900 ) )
          return fail( __LINE__ );
        if( !self( 85 ) || !player.hasStatusEffect( 117 ) )
          return fail( __LINE__ );
        const bool strong = native && cap >= 44;
        if( std::abs( player.getModifier( ParamModifier::DamageDealtPercent ) - ( strong ? 1.30f : 1.10f ) ) > 0.001f ||
            std::abs( player.getModifier( ParamModifier::DamageTakenPercent ) - ( strong ? 1.15f : 1.25f ) ) > 0.001f )
          return fail( __LINE__ );
        player.removeSingleStatusEffectById( 117 );
        TestAction mantra( player.getAsChara(), 65, 0 );
        TestAction wind( player.getAsChara(), 57, 0 );
        if( !mantra.init() || !wind.init() || wind.entry().curePotency != ( native ? 450 : 650 ) ||
            mantra.entry().statuses.target.at( 0 ).modifiers.at( 0 ).value != ( !native && cap >= 48 ? 20 : 5 ) )
          return fail( __LINE__ );
      }
      player.setLevel( previous );
    }
    player.setClassJob( ClassJob::Gladiator );
    const auto gladiator = player.getLevel();
    player.setLevel( 60 );
    for( const auto cap : { 43, 44 } )
    {
      player.setLevelSync( cap );
      if( !self( 13 ) || !player.hasStatusEffect( 73 ) ||
          player.getStatusEffectById( 73 )->getDuration() != ( cap == 43 ? 15000 : 25000 ) )
        return fail( __LINE__ );
      player.removeSingleStatusEffectById( 73 );
    }
    player.setLevel( gladiator );
    player.setClassJob( ClassJob::Dragoon );
    const auto dragoon = player.getLevel();
    player.setLevel( 60 );
    for( const auto cap : { 27, 28, 31, 32, 39, 40, 47, 48 } )
    {
      player.setLevelSync( cap );
      TestAction sweep( player.getAsChara(), 82, 0 ), surge( player.getAsChara(), 83, 0 );
      TestAction heavy( player.getAsChara(), 79, 0 ), disembowel( player.getAsChara(), 87, 0 );
      if( !sweep.init() || !surge.init() || !heavy.init() || !disembowel.init() ||
          sweep.recast() != ( cap < 28 ? 30000 : 20000 ) || surge.recast() != ( cap < 32 ? 90000 : 50000 ) ||
          heavy.entry().statuses.caster.at( 0 ).duration != ( cap < 40 ? 12000 : 24000 ) ||
          disembowel.entry().statuses.target.at( 0 ).duration != ( cap < 48 ? 20000 : 30000 ) )
        return fail( __LINE__ );
    }
    player.setLevelSync( 0 );
    // Use normal request dispatch and weave Jump without breaking the thrust chain.
    const auto previousCombo = player.getLastComboActionId();
    const auto previousTp = player.getTp();
    player.setLastComboActionId( 0 );
    player.setTp( 1000 );
    {
      Tests::SimulationClock::Scope timer( Common::Util::getTimeMs() + 1000 );
      auto& actions = Common::Service< Manager::ActionMgr >::ref();
      uint32_t request = 0x10000;
      for( uint32_t id : { 75, 78, 92, 84 } )
      {
        enemy.resetHp();
        const auto before = player.getTp();
        if( !actions.handleTargetedAction( player, id, enemy.getId(), ++request ) )
          return fail( __LINE__ );
        impact();
        if( player.getLastComboActionId() != ( id == 92 ? 78u : id ) ||
            ( id != 92 && player.getTp() >= before ) )
          return fail( __LINE__ );
        timer.advance( id == 78 ? 700 : id == 92 ? 1800 : 2500 );
      }
    }
    player.resetRecastGroups();
    player.setLastComboActionId( previousCombo );
    player.setTp( previousTp );
    enemy.resetHp();
    Logger::info( "True Thrust, Vorpal Thrust and Full Thrust combo passed" );

    if( Action::Dragoon::canUse( player, 3555 ) || !self( 3553 ) ||
        !Action::Dragoon::canUse( player, 3555 ) || Action::Dragoon::canUse( player, 3554 ) ||
        Action::Dragoon::canUse( player, 3556 ) )
      return fail( __LINE__ );
    if( !self( 93 ) || !player.hasStatusEffect( 120 ) )
      return fail( __LINE__ );
    TestAction jump( player.getAsChara(), 92, 0 ), line( player.getAsChara(), 3555, 0 );
    if( !jump.init() || !line.init() )
      return fail( __LINE__ );
    uint16_t potency = 200;
    Action::Dragoon::onHit( player, jump, potency );
    if( potency != 390 || player.hasStatusEffect( 120 ) )
      return fail( __LINE__ );
    Action::Dragoon::onHit( player, line, potency );
    line.getActionResultBuilder()->sendActionResults( { player.getAsChara() } );
    impact();
    const auto left = Action::Dragoon::remaining( player, 736 );
    if( !left || left > 5000 )
      return fail( __LINE__ );
    player.removeSingleStatusEffectById( 736 );
    player.setHp( 1 );
    if( !self( 57 ) || player.getHp() <= 1 )
      return fail( __LINE__ );
    TestAction protectedCast( player.getAsChara(), 120, 0 ), instant( player.getAsChara(), 120, 0 );
    if( !self( 143 ) || !protectedCast.init() || !protectedCast.hasCastTime() )
      return fail( __LINE__ );
    protectedCast.prepareSpellCast();
    protectedCast.setInterrupted( Common::ActionInterruptType::DamageInterrupt );
    if( protectedCast.isInterrupted() )
      return fail( __LINE__ );
    protectedCast.setInterrupted( Common::ActionInterruptType::RegularInterrupt );
    if( !protectedCast.isInterrupted() || !player.hasStatusEffect( 160 ) || !self( 150 ) || !instant.init() )
      return fail( __LINE__ );
    instant.prepareSpellCast();
    if( instant.hasCastTime() || !player.hasStatusEffect( 167 ) )
      return fail( __LINE__ );
    player.removeStatusEffectById( { 160, 167 } );
    // Both actions have base potency rows. A missing script can otherwise look like a hit.
    for( const auto id : { 2248, 2256 } )
    {
      TestAction rogue( player.getAsChara(), id, 0 );
      if( !rogue.init() || !Common::Service< Scripting::ScriptMgr >::ref().onExecute( rogue ) )
        return fail( __LINE__ );
    }
    player.setLevel( dragoon );
    player.setClassJob( ClassJob::Paladin );
    const auto paladinLevel = player.getLevel();
    player.setLevel( 60 );
    player.calculateStats();
    // Exercise the registered scripts, the combo table and actual action results.
    for( const auto cap : { 13, 14, 27, 28, 39, 40, 43, 44, 47, 48 } )
    {
      player.setLevelSync( cap );
      const auto rampart = cap < 14 ? 0.90f : 0.80f;
      const auto sentinel = cap < 48 ? 0.70f : 0.60f;
      const auto damageTaken = [&]( float expected ) {
        return std::abs( player.getModifier( ParamModifier::DamageTakenPercent ) - expected ) < 0.001f;
      };
      if( !self( 10 ) || !damageTaken( rampart ) ) return fail( __LINE__ );
      if( cap >= 38 )
      {
        if( !self( 17 ) || !damageTaken( rampart * sentinel ) ) return fail( __LINE__ );
        player.removeSingleStatusEffectById( 71 );
        if( !damageTaken( sentinel ) || !self( 10 ) || !damageTaken( rampart * sentinel ) )
          return fail( __LINE__ );
        player.removeSingleStatusEffectById( 74 );
      }
      player.removeSingleStatusEffectById( 71 );
      if( !damageTaken( 1.f ) || !self( 20 ) || !player.hasStatusEffect( 76 ) ||
          player.getStatusEffectById( 76 )->getDuration() != ( cap < 28 ? 20000 : 30000 ) )
        return fail( __LINE__ );
      if( cap == 28 )
      {
        auto source = player.getAsChara();
        auto victim = enemy.getAsChara();
        for( auto id : { 9, 141 } )
        {
          enemy.resetHp();
          TestAction action( source, id, 0 );
          action.setTargetId( enemy.getId() );
          if( !action.init() ) return fail( __LINE__ );
          auto builder = action.getActionResultBuilder();
          builder->damage( source, victim, 100, Common::TypeDamageHp );
          builder->sendActionResults( { victim } );
          impact();
          if( enemy.getMaxHp() - enemy.getHp() != ( id == 9 ? 130 : 100 ) ) return fail( __LINE__ );
        }
      }
      player.removeSingleStatusEffectById( 76 );
      if( cap < 38 ) continue;
      if( !self( 13 ) || !player.hasStatusEffect( 73 ) ||
          player.getStatusEffectById( 73 )->getDuration() != ( cap < 44 ? 15000 : 25000 ) )
        return fail( __LINE__ );
      if( cap == 44 )
      {
        auto source = enemy.getAsChara();
        auto victim = player.getAsChara();
        player.resetHp();
        TestAction fire( source, 141, 0 );
        fire.setTargetId( player.getId() );
        if( !fire.init() ) return fail( __LINE__ );
        auto builder = fire.getActionResultBuilder();
        const auto critical = static_cast< uint32_t >( std::round( 100.f * Math::CalcStats::criticalHitBonus( enemy ) ) );
        builder->damage( source, victim, critical, Common::TypeCriticalDamageHp );
        builder->sendActionResults( { victim } );
        impact();
        Common::Service< Manager::TaskMgr >::ref().update( Common::Util::getTimeMs() + 2000 );
        const auto expected = Math::CalcStats::calcBNpcDamageTaken( enemy, player, 100,
          static_cast< uint8_t >( Common::ActionType::Magical ) );
        if( player.getMaxHp() - player.getHp() != expected ) return fail( __LINE__ );
      }
      player.removeSingleStatusEffectById( 73 );
      for( auto previous : { 0, 11, 11 } )
      {
        enemy.resetHp();
        player.setLastComboActionId( previous );
        TestAction halone( player.getAsChara(), 21, 0 );
        halone.setTargetId( enemy.getId() );
        if( !halone.init() ) return fail( __LINE__ );
        halone.buildActionResults();
        impact();
        auto strength = enemy.getStatusEffectById( 724 );
        if( static_cast< bool >( strength ) != ( previous == 11 ) ||
            ( strength && strength->getDuration() != 20000 ) ||
            std::abs( enemy.getModifier( ParamModifier::StrengthPercent ) -
                      ( !previous ? 1.f : cap < 40 ? 0.95f : 0.90f ) ) > 0.001f ) return fail( __LINE__ );
      }
      enemy.removeSingleStatusEffectById( 724 );
      player.setLastComboActionId( 0 );
    }
    player.setLevelSync( 0 );
    player.calculateStats();
    player.resetHp();
    enemy.resetHp();
    Logger::info( "Paladin mitigation stacking, Awareness, physical Fight or Flight and Halone combo passed" );
    if( !self( 26 ) || !player.hasStatusEffect( 78 ) || !self( 28 ) || player.hasStatusEffect( 78 ) ||
        !player.hasStatusEffect( 79 ) || std::abs( player.getModifier( ParamModifier::DamageTakenPercent ) - 0.8f ) > 0.001f ||
        !self( 28 ) || player.hasStatusEffect( 79 ) )
      return fail( __LINE__ );
    if( !self( 30 ) || !player.hasStatusEffect( 82 ) || player.getStatusEffectById( 82 )->getDuration() != 10000 )
      return fail( __LINE__ );
    const auto hit = [&]( uint32_t damage, uint8_t type ) {
      Action::ActionResult strike( enemy.getAsChara(), player.getAsChara() );
      strike.damage( damage, Common::TypeDamageHp, type );
      strike.execute();
    };
    player.setHp( 100 );
    hit( 25, static_cast< uint8_t >( Common::ActionType::Slashing ) );
    if( player.getHp() != 100 )
      return fail( __LINE__ );
    hit( 25, 0 ); // fixed damage
    if( player.getHp() != 75 )
      return fail( __LINE__ );
    player.removeSingleStatusEffectById( 82 );
    player.setLevel( paladinLevel );
    for( auto job : { ClassJob::Marauder, ClassJob::Warrior, ClassJob::Gladiator } )
    {
      player.setClassJob( job );
      const auto previous = player.getLevel();
      player.setLevel( 60 );
      for( auto cap : { 13, 14, 27, 28, 35, 36, 39, 40, 43, 44, 47, 48 } )
      {
        player.setLevelSync( cap );
        const int level = job == ClassJob::Gladiator ? 0 : cap;
        TestAction foresight( player.getAsChara(), 32, 0 ), fracture( player.getAsChara(), 33, 0 );
        TestAction mercy( player.getAsChara(), 36, 0 ), berserk( player.getAsChara(), 38, 0 );
        TestAction maim( player.getAsChara(), 37, 0 ), thrill( player.getAsChara(), 40, 0 );
        if( !foresight.init() || !fracture.init() || !mercy.init() || !berserk.init() || !maim.init() || !thrill.init() ||
            foresight.recast() != ( level >= 14 ? 90000 : 120000 ) ||
            mercy.recast() != ( level >= 40 ? 40000 : 90000 ) ||
            fracture.entry().statuses.target.at( 0 ).duration != ( level >= 28 ? 30000 : 18000 ) ||
            maim.entry().statuses.caster.at( 0 ).duration != ( level >= 48 ? 24000 : 18000 ) ||
            berserk.entry().statuses.caster.at( 0 ).duration != ( level >= 36 ? 20000 : 15000 ) ||
            thrill.entry().statuses.caster.at( 0 ).modifiers.at( 0 ).value != ( level >= 44 ? 20 : 10 ) )
          return fail( __LINE__ );
      }
      player.setLevelSync( 0 );
      player.setLevel( previous );
    }
    player.setClassJob( ClassJob::Warrior );
    const auto warriorLevel = player.getLevel();
    player.setLevel( 60 );
    player.calculateStats();
    for( auto cap : { 43, 44 } )
    {
      player.setLevelSync( cap );
      player.calculateStats();
      const auto baseHp = player.getMaxHp();
      player.setHp( 100 );
      if( !self( 40 ) || player.getMaxHp() != static_cast< uint32_t >( baseHp * ( cap == 43 ? 1.10f : 1.20f ) ) ||
          player.getHp() != 100 + player.getMaxHp() - baseHp ) return fail( __LINE__ );
      const auto restored = player.getHp();
      if( !self( 40 ) || player.getHp() != restored ) return fail( __LINE__ );
      player.resetHp();
      player.removeSingleStatusEffectById( 87 );
      if( player.getMaxHp() != baseHp || player.getHp() != baseHp ) return fail( __LINE__ );
    }
    player.setLevelSync( 0 );
    player.calculateStats();
    player.resetHp();
    {
      Tests::SimulationClock::Scope timer( Common::Util::getTimeMs() + 1000 );
      const auto attack = player.getStatValue( Common::BaseParam::AttackPower );
      if( !attack || !self( 38 ) || player.getStatValue( Common::BaseParam::AttackPower ) != attack * 3 / 2 )
        return fail( __LINE__ );
      player.removeSingleStatusEffectById( 86 );
      if( player.hasStatusEffect( 6 ) || !self( 38 ) ) return fail( __LINE__ );
      timer.advance( 20001 );
      player.updateStatusEffects();
      TestAction swing( player.getAsChara(), 31, 0 );
      swing.setTargetId( enemy.getId() );
      if( !swing.init() || swing.checkCast() || !player.hasStatusEffect( 6 ) ||
          player.getStatusEffectById( 6 )->getDuration() != 5000 ||
          player.getStatValue( Common::BaseParam::AttackPower ) != attack ) return fail( __LINE__ );
      timer.advance( 5001 );
      player.updateStatusEffects();
      if( !swing.checkCast() || player.hasStatusEffect( 6 ) ) return fail( __LINE__ );
    }
    for( auto id : { 33, 33, 37, 37 } )
    {
      enemy.resetHp();
      player.setLastComboActionId( id == 37 ? 31 : 0 );
      TestAction strike( player.getAsChara(), id, 0 );
      strike.setTargetId( enemy.getId() );
      if( !strike.init() ) return fail( __LINE__ );
      strike.buildActionResults();
      impact();
    }
    int fractures = 0;
    for( auto& [ slot, status ] : enemy.getStatusEffectMap() )
      if( status->getId() == 244 && status->getSrcActorId() == player.getId() ) ++fractures;
    if( fractures != 1 || !player.hasStatusEffect( 85 ) || player.getStatusEffectById( 85 )->getDuration() != 24000 )
      return fail( __LINE__ );
    enemy.removeSingleStatusEffectById( 244 );
    player.removeSingleStatusEffectById( 85 );
    player.setLastComboActionId( 0 );
    TestAction mercy( player.getAsChara(), 36, 0 );
    mercy.setTargetId( enemy.getId() );
    const auto threshold = ( enemy.getMaxHp() + 4 ) / 5;
    enemy.setHp( threshold );
    if( !mercy.init() || mercy.checkCast() ) return fail( __LINE__ );
    enemy.setHp( threshold - 1 );
    if( !mercy.checkCast() ) return fail( __LINE__ );
    enemy.resetHp();
    Logger::info( "Marauder trait thresholds, Warrior combo, Berserk expiry and Thrill of Battle passed" );
    TestAction infuriate( player.getAsChara(), 52, 0 ), cleave( player.getAsChara(), 3549, 0 );
    if( !infuriate.init() || infuriate.preCheck() || !cleave.init() || cleave.hasResources() )
      return fail( __LINE__ );
    if( !self( 48 ) || !player.hasStatusEffect( 91 ) || !self( 3551 ) || !player.hasStatusEffect( 93 ) ||
        !self( 3548 ) || player.hasStatusEffect( 91 ) || player.hasStatusEffect( 93 ) ||
        !player.hasStatusEffect( 729 ) || !player.hasStatusEffect( 730 ) )
      return fail( __LINE__ );
    player.removeSingleStatusEffectById( 735 );
    player.setTp( 50 );
    if( !self( 3552 ) || player.getTp() != 250 || !self( 52 ) || !player.hasStatusEffect( 734 ) ||
        player.hasStatusEffect( 730 ) || player.getModifier( ParamModifier::CriticalHit ) != 10 ||
        !self( 48 ) || !player.hasStatusEffect( 97 ) || player.hasStatusEffect( 734 ) || !self( 3548 ) ||
        !cleave.consumeResources() || cleave.consumeResources() || !self( 3548 ) || player.hasStatusEffect( 729 ) )
      return fail( __LINE__ );
    if( !self( 3548 ) || !self( 52 ) || !player.hasStatusEffect( 734 ) )
      return fail( __LINE__ );
    player.removeSingleStatusEffectById( 729 );
    if( player.hasStatusEffect( 734 ) || cleave.hasResources() )
      return fail( __LINE__ );
    player.addStatusEffectById( Sapphire::StatusEffect::make_StatusEffect(
      409, player.getAsChara(), player.getAsChara(), 6000, 3000 ) );
    player.setHp( 100 );
    hit( 200, static_cast< uint8_t >( Common::ActionType::Magical ) );
    if( player.getHp() != 1 )
      return fail( __LINE__ );
    player.removeSingleStatusEffectById( 409 );
    player.setLevel( warriorLevel );
    player.setClassJob( ClassJob::Whitemage );
    const auto whiteLevel = player.getLevel();
    player.setLevel( 60 );
    player.calculateStats();
    {
      // Select rolls on both sides of each threshold using the server's own
      // distribution. Restore the stream so other suites see the same draws.
      auto& random = Common::Service< Common::Random::RNGMgr >::ref();
      auto engine = random.getRNGEngine();
      const auto saved = *engine;
      engine->seed( 124135 );
      for( auto cap : { 15, 16, 35, 36 } )
      {
        player.setLevelSync( cap );
        player.calculateStats();
        TestAction skin( player.getAsChara(), 129, 0 );
        const auto expected = Math::CalcStats::actionTimeMs( player, Common::ActionCategory::Spell, cap < 36 ? 3000 : 2500 );
        if( !skin.init() || skin.getCastTime() != expected ) return fail( __LINE__ );
        skin.prepareSpellCast();
        if( skin.getCastTime() != expected ) return fail( __LINE__ );
        for( auto roll : { 20, 21 } )
        {
          TestAction medica( player.getAsChara(), 124, 0 );
          if( !medica.init() || !selectTraitRoll( roll ) ) return fail( __LINE__ );
          const auto full = Math::CalcStats::calculateMpCost( player, medica.getActionData()->data().CostValue );
          const auto before = *engine;
          player.setMp( full - 1 );
          if( medica.hasResources() || medica.consumeResources() ) return fail( __LINE__ );
          player.setMp( full );
          if( !medica.hasResources() || !medica.hasResources() || *engine != before || !medica.consumeResources() ||
              player.getMp() != ( cap >= 16 && roll == 20 ? full - full / 2 : 0 ) ) return fail( __LINE__ );
        }
      }
      for( auto id : { 120, 135 } )
      {
        const auto level = id == 120 ? 32 : 44;
        const auto proc = id == 120 ? 155 : 156;
        const auto follow = id == 120 ? 135 : 131;
        for( auto cap : { level - 1, level } )
        {
          player.setLevelSync( cap );
          player.calculateStats();
          player.resetMp();
          if( !selectTraitRoll( 16 ) || !self( id ) || player.hasStatusEffect( proc ) ||
              !selectTraitRoll( 15 ) || !self( id ) || player.hasStatusEffect( proc ) != ( cap == level ) )
            return fail( __LINE__ );
        }
        auto status = player.getStatusEffectById( proc );
        if( !status || status->getDuration() != 15000 ) return fail( __LINE__ );
        TestAction missed( player.getAsChara(), follow, 0 );
        missed.setTargetId( Common::INVALID_GAME_OBJECT_ID );
        if( !missed.init() || missed.preCheck() || !player.hasStatusEffect( proc ) ) return fail( __LINE__ );
        TestAction next( player.getAsChara(), follow, 0 );
        next.setTargetId( player.getId() );
        if( !next.init() || !next.preCheck() ) return fail( __LINE__ );
        const auto full = Math::CalcStats::calculateMpCost( player, next.getActionData()->data().CostValue );
        const auto reduced = id == 120 ? 0 : full / 2;
        player.setMp( 0 );
        if( reduced && ( next.hasResources() || next.consumeResources() ) ) return fail( __LINE__ );
        player.setMp( reduced );
        TestAction cancelled( player.getAsChara(), follow, 0 );
        cancelled.setTargetId( player.getId() );
        if( !cancelled.init() || !cancelled.hasResources() ) return fail( __LINE__ );
        cancelled.setInterrupted( Common::ActionInterruptType::RegularInterrupt );
        cancelled.execute();
        if( !next.hasResources() || !next.hasResources() || player.getMp() != reduced ||
            !player.hasStatusEffect( proc ) || !next.consumeResources() || player.getMp() ||
            player.hasStatusEffect( proc ) || next.hasResources() ) return fail( __LINE__ );
        Tests::SimulationClock::Scope timer( Common::Util::getTimeMs() + 1000 );
        player.resetMp();
        if( !selectTraitRoll( 15 ) || !self( id ) || !player.hasStatusEffect( proc ) ) return fail( __LINE__ );
        timer.advance( 15001 );
        player.updateStatusEffects();
        if( player.hasStatusEffect( proc ) ) return fail( __LINE__ );
      }
      player.setLevelSync( 0 );
      for( auto job : { ClassJob::Conjurer, ClassJob::Paladin } )
      {
        player.setClassJob( job );
        const auto previous = player.getLevel();
        player.setLevel( 60 );
        const bool native = job == ClassJob::Conjurer;
        TestAction borrowed( player.getAsChara(), 129, 0 );
        if( !borrowed.init() || borrowed.getCastTime() != Math::CalcStats::actionTimeMs(
              player, Common::ActionCategory::Spell, native ? 2500 : 3000 ) ||
            !selectTraitRoll( 15 ) || !self( 120 ) || player.hasStatusEffect( 155 ) != native ) return fail( __LINE__ );
        player.removeSingleStatusEffectById( 155 );
        player.setLevel( previous );
      }
      player.setClassJob( ClassJob::Whitemage );
      *engine = saved;
      player.setLevelSync( 0 );
      player.calculateStats();
      player.resetMp();
      Logger::info( "Conjurer trait gates, Medica, Quick Stoneskin, Freecure and Overcure passed" );
      using Common::BaseParam;
      using Math::CalcStats;
      const auto intellect = player.getStatValue( BaseParam::Intelligence );
      const auto mind = player.getStatValue( BaseParam::Mind );
      if( intellect == mind || !self( 122 ) || !player.hasStatusEffect( 145 ) )
        return fail( __LINE__ );
      player.calculateStats();
      if( player.getStatValue( BaseParam::Intelligence ) != mind || player.getStatValue( BaseParam::Mind ) != intellect ||
          player.getStatValue( BaseParam::AttackMagicPotency ) != mind ||
          player.getStatValue( BaseParam::HealingMagicPotency ) != intellect )
        return fail( __LINE__ );

      // Compare the same effective magic stats and random rolls with and without the stance.
      auto spells = [&] {
        *engine = saved;
        const auto damage = CalcStats::calcActionDamage( player, 10000, BaseParam::Intelligence, 40, 0, false, false );
        const auto heal = CalcStats::calcActionHealing( player, 10000, 40 );
        return std::pair{ damage.first, heal.first };
      };
      const auto active = spells();
      if( !self( 122 ) || player.hasStatusEffect( 145 ) ||
          player.getStatValue( BaseParam::Intelligence ) != intellect || player.getStatValue( BaseParam::Mind ) != mind )
        return fail( __LINE__ );
      const auto attack = static_cast< uint32_t >( BaseParam::AttackMagicPotency );
      const auto healing = static_cast< uint32_t >( BaseParam::HealingMagicPotency );
      std::swap( player.m_baseStats[ attack ], player.m_baseStats[ healing ] );
      std::swap( player.m_bonusStats[ attack ], player.m_bonusStats[ healing ] );
      const auto reference = spells();
      player.calculateStats();
      *engine = saved;
      if( !reference.first || !reference.second || std::abs( active.first - reference.first * 1.1f ) > 2.f ||
          std::abs( active.second - reference.second * 0.8f ) > 2.f )
        return fail( __LINE__ );
      Logger::info( "Cleric Stance swap, spell modifiers and removal passed" );
    }
    for( auto cap : { 47, 48 } )
    {
      player.setLevelSync( cap );
      if( !self( 130 ) || !player.hasStatusEffect( 154 ) ||
          player.getStatusEffectById( 154 )->getTickEffect().second != ( cap == 47 ? 60 : 80 ) )
        return fail( __LINE__ );
      player.setMp( 0 );
      player.getStatusEffectById( 154 )->onTick();
      if( !player.getMp() )
        return fail( __LINE__ );
      player.removeSingleStatusEffectById( 154 );
    }
    player.setLevelSync( 0 );
    player.setHp( 1 );
    if( !self( 137 ) || !player.hasStatusEffect( 158 ) || player.getHp() != 1 ||
        !self( 140 ) || player.getHp() != player.getMaxHp() )
      return fail( __LINE__ );
    player.removeSingleStatusEffectById( 158 );
    TestAction normal( player.getAsChara(), 120, 0 ), quick( player.getAsChara(), 120, 0 );
    if( !normal.init() || !self( 136 ) || !quick.init() || quick.getCastTime() >= normal.getCastTime() ||
        quick.recast() >= normal.recast() )
      return fail( __LINE__ );
    player.removeSingleStatusEffectById( 157 );
    if( !self( 138 ) || !player.hasStatusEffect( 159 ) )
      return fail( __LINE__ );
    for( auto id : { 120, 3570 } )
    {
      auto caster = player.getAsChara();
      TestAction heal( caster, id, 0 );
      if( !heal.init() )
        return fail( __LINE__ );
      player.setHp( 1 );
      auto builder = heal.getActionResultBuilder();
      builder->heal( caster, caster, 100, Common::TypeRecoverHp );
      builder->sendActionResults( { caster } );
      impact();
      if( player.getHp() != ( id == 120 ? 131 : 101 ) )
        return fail( __LINE__ );
    }
    player.removeSingleStatusEffectById( 159 );
    player.setLevel( whiteLevel );
    Logger::info( "Paladin oaths, Warrior stance swaps and spenders, White Mage healing, timing and refresh passed" );
    namespace acn = Action::Arcanist;
    player.setClassJob( ClassJob::Arcanist );
    const auto arcanistLevel = player.getLevel();
    player.setLevel( 60 );
    player.calculateStats();
    auto stacks = [&]( uint16_t status ) {
      auto effect = player.getStatusEffectById( status );
      return effect ? effect->getParam() : 0;
    };
    for( auto level : { 6, 8, 19, 20, 27, 28, 39, 40, 43, 44 } )
    {
      player.setLevelSync( level );
      // Sync changes maximum MP. Resolve it before the ability snapshots 20%.
      player.calculateStats();
      player.setMp( 0 );
      const auto limit = level < 8 ? 0 : level < 20 ? 1 : level < 40 ? 2 : 3;
      if( !self( 166 ) || player.getMp() != player.getMaxMp() / 5 || stacks( 304 ) != limit )
      {
        Logger::error( "Aetherflow sync {}, MP {}/{}, stacks {} of {}", level, player.getMp(), player.getMaxMp(),
                       stacks( 304 ), limit );
        return fail( __LINE__ );
      }
      TestAction drain( player.getAsChara(), 167, 0 ), virus( player.getAsChara(), 169, 0 ),
                 eye( player.getAsChara(), 175, 0 );
      if( !drain.init() || !virus.init() || !eye.init() ||
          virus.entry().statuses.target.size() != ( level < 28 ? 1 : 2 ) ||
          ( eye.recast() == 120000 ) != ( level >= 44 ) )
        return fail( __LINE__ );
      for( int left = limit; left; --left )
        if( !drain.hasResources() || stacks( 304 ) != left || !drain.consumeResources() || stacks( 304 ) != left - 1 )
          return fail( __LINE__ );
      if( drain.hasResources() || drain.consumeResources() )
        return fail( __LINE__ );
    }
    player.setLevelSync( 0 );
    player.setClassJob( ClassJob::Summoner );
    player.calculateStats();
    if( !self( 166 ) || stacks( 304 ) != 3 )
      return fail( __LINE__ );
    player.setLevelSync( 19 );
    if( stacks( 304 ) != 1 )
      return fail( __LINE__ );
    player.setLevelSync( 0 );
    if( !self( 166 ) || stacks( 304 ) != 3 )
      return fail( __LINE__ );
    TestAction trance( player.getAsChara(), 3581, 0 ), flare( player.getAsChara(), 3582, 0 );
    trance.setTargetId( player.getId() );
    if( !trance.init() || !flare.init() || trance.hasResources() || flare.preCheck() )
      return fail( __LINE__ );
    for( int n = 1; n <= 3; ++n )
    {
      auto caster = player.getAsChara();
      TestAction drain( caster, 167, 0 );
      if( !drain.init() || !drain.consumeResources() )
        return fail( __LINE__ );
      auto builder = drain.getActionResultBuilder();
      acn::grant( player, *builder, acn::Trail );
      builder->sendActionResults( { caster } );
      impact();
      if( stacks( 807 ) != n || trance.hasResources() != ( n == 3 ) )
        return fail( __LINE__ );
    }
    if( !trance.consumeResources() || stacks( 807 ) || !self( 3581 ) || !player.hasStatusEffect( 808 ) ||
        player.getModifier( ParamModifier::MagicDamagePercent ) < 1.09f )
      return fail( __LINE__ );
    TestAction ruin( player.getAsChara(), 3579, 0 );
    if( !ruin.init() )
      return fail( __LINE__ );
    player.setMp( Math::CalcStats::calculateMpCost( player, 2 ) );
    if( !ruin.hasResources() )
      return fail( __LINE__ );
    player.setLevelSync( 57 );
    if( player.hasStatusEffect( 808 ) || ruin.hasResources() )
      return fail( __LINE__ );
    player.setLevelSync( 0 );
    TestAction tri( player.getAsChara(), 3580, 0 );
    auto victim = enemy.getAsChara();
    if( !tri.init() || tri.entry().statuses.target.size() != 3 )
      return fail( __LINE__ );
    for( const auto& dot : tri.entry().statuses.target )
      tri.applyStatusEffect( victim, dot, false );
    tri.getActionResultBuilder()->sendActionResults( { victim } );
    impact();
    if( acn::fester( player, enemy ) != 300 || acn::fester( enemy, enemy ) != 0 )
      return fail( __LINE__ );
    enemy.removeSingleStatusEffectById( 180 );
    if( acn::fester( player, enemy ) != 200 )
      return fail( __LINE__ );
    enemy.removeStatusEffectById( { 179, 189 } );
    player.setClassJob( ClassJob::Scholar );
    player.calculateStats();
    const auto cure = [&]( int spell, bool crit ) {
      auto caster = player.getAsChara();
      TestAction action( caster, spell, 0 );
      if( !action.init() ) return false;
      auto builder = action.getActionResultBuilder();
      builder->heal( caster, caster, 100, crit ? Common::TypeCriticalRecoverHp : Common::TypeRecoverHp );
      builder->sendActionResults( { caster } );
      impact();
      return true;
    };
    auto ward = [&] {
      auto effect = player.getStatusEffectById( 297 );
      return effect ? acn::barrier( *effect ) : 0;
    };
    player.resetHp();
    if( !cure( 185, true ) || ward() != 200 || !cure( 186, true ) || ward() != 200 )
      return fail( __LINE__ );
    hit( 125, static_cast< uint8_t >( Common::ActionType::Slashing ) );
    if( ward() != 75 || player.getHp() != player.getMaxHp() || !cure( 186, true ) || ward() != 100 )
      return fail( __LINE__ );
    player.removeSingleStatusEffectById( 297 );
    player.setHp( 1 );
    if( !self( 3586 ) || !cure( 185, true ) || player.getHp() != 301 || ward() )
      return fail( __LINE__ );
    player.removeSingleStatusEffectById( 792 );
    if( !self( 166 ) )
      return fail( __LINE__ );
    TestAction soil( player.getAsChara(), 188, 0 );
    soil.setPos( player.getPos() );
    if( !soil.init() || !soil.preCheck() || !soil.consumeResources() || stacks( 304 ) != 2 )
      return fail( __LINE__ );
    soil.buildActionResults();
    impact();
    auto field = player.getStatusEffectById( 298 );
    if( !field || !player.getAreaObject() )
      return fail( __LINE__ );
    field->onTick();
    if( !player.hasStatusEffect( 299 ) || std::abs( player.getModifier( ParamModifier::DamageTakenPercent ) - 0.9f ) > 0.001f )
      return fail( __LINE__ );
    player.removeStatusEffectById( { 298, 299, 166 } );
    if( player.getAreaObject() )
      return fail( __LINE__ );
    // Test the MP waiver without relying on the random Soil proc.
    player.addStatusEffectById( Sapphire::StatusEffect::make_StatusEffect(
      166, player.getAsChara(), player.getAsChara(), 15000, 3000 ) );
    player.setMp( 0 );
    TestAction succor( player.getAsChara(), 186, 0 );
    if( !succor.init() || !succor.hasResources() || !succor.consumeResources() ||
        player.hasStatusEffect( 166 ) || succor.hasResources() )
      return fail( __LINE__ );
    player.resetMp();
    player.resetHp();
    if( !self( 3586 ) || !self( 185 ) || player.hasStatusEffect( 792 ) || ward() )
      return fail( __LINE__ );
    player.setLevel( arcanistLevel );
    Logger::info( "Aetherdam levels, stack costs, attunement, owned DoTs, Galvanize and Emergency Tactics passed" );

    const auto rangedFail = []( int line ) {
      Logger::error( "Ranged action regression at line {}", line );
      return false;
    };
    const auto shoot = [&]( uint16_t id ) {
      enemy.resetHp();
      TestAction skill( player.getAsChara(), id, 0 );
      skill.setTargetId( enemy.getId() );
      if( !skill.init() ) return false;
      skill.buildActionResults();
      impact();
      return skill.getHitChara() == enemy.getAsChara() && !skill.isInterrupted();
    };

    player.setClassJob( ClassJob::Blackmage );
    const auto thmLevel = player.getLevel();
    player.setLevel( 60 );
    player.calculateStats();
    player.resetHp();
    player.resetMp();
    TestAction convert( player.getAsChara(), 158, 0 ), flareCost( player.getAsChara(), 162, 0 );
    convert.setTargetId( player.getId() );
    if( !convert.init() || !flareCost.init() ) return rangedFail( __LINE__ );
    const auto sacrifice = player.getMaxHp() / 5;
    player.setHp( sacrifice );
    player.setMp( 0 );
    if( convert.consumeResources() || player.getHp() != sacrifice || flareCost.hasResources() )
      return rangedFail( __LINE__ );
    player.resetHp();
    if( !convert.consumeResources() || player.getHp() != player.getMaxHp() - sacrifice ||
        !self( 158 ) || player.getMp() != player.getMaxMp() * 30 / 100 || !flareCost.consumeResources() || player.getMp() )
      return rangedFail( __LINE__ );
    player.resetMp();
    if( !self( 161 ) || !player.hasStatusEffect( 169 ) ) return rangedFail( __LINE__ );
    const auto beforeWall = player.getHp();
    hit( 5, static_cast< uint8_t >( Common::ActionType::Magical ) );
    hit( 5, static_cast< uint8_t >( Common::ActionType::Slashing ) );
    if( player.getHp() != beforeWall - 5 ) return rangedFail( __LINE__ );
    player.removeSingleStatusEffectById( 169 );
    if( !self( 3574 ) || !shoot( 141 ) || !player.hasStatusEffect( 165 ) || player.hasStatusEffect( 867 ) )
      return rangedFail( __LINE__ );
    player.setMp( 0 );
    TestAction fire3( player.getAsChara(), 152, 0 );
    fire3.setTargetId( enemy.getId() );
    if( !fire3.init() || fire3.hasCastTime() || !fire3.consumeResources() || !shoot( 152 ) ||
        !player.hasStatusEffect( 175 ) || player.hasStatusEffect( 165 ) || fire3.hasResources() )
      return rangedFail( __LINE__ );
    player.resetMp();
    TestAction fire4( player.getAsChara(), 3577, 0 ), ice4( player.getAsChara(), 3576, 0 );
    fire4.setTargetId( enemy.getId() );
    ice4.setTargetId( enemy.getId() );
    if( !fire4.init() || !ice4.init() || fire4.checkCast() || !self( 3575 ) || !fire4.checkCast() || ice4.checkCast() ||
        !shoot( 154 ) || !player.hasStatusEffect( 178 ) || player.hasStatusEffect( 175 ) || !ice4.checkCast() || fire4.checkCast() )
      return rangedFail( __LINE__ );
    for( const auto duration : { 25000, 20000 } )
    {
      if( !shoot( 3576 ) ) return rangedFail( __LINE__ );
      auto enochian = player.getStatusEffectById( 868 );
      if( !enochian || enochian->getDuration() != duration ) return rangedFail( __LINE__ );
    }
    if( !self( 3574 ) || !shoot( 144 ) || !player.hasStatusEffect( 164 ) || !enemy.hasStatusEffect( 161 ) )
      return rangedFail( __LINE__ );
    TestAction storm( player.getAsChara(), 153, 0 );
    storm.setTargetId( enemy.getId() );
    player.setMp( 0 );
    if( !storm.init() || storm.hasCastTime() || !storm.consumeResources() ) return rangedFail( __LINE__ );
    storm.buildActionResults();
    impact();
    if( storm.entry().potency != 390 || player.hasStatusEffect( 164 ) ||
        enemy.hasStatusEffect( 161 ) || !enemy.hasStatusEffect( 163 ) ) return rangedFail( __LINE__ );
    enemy.removeSingleStatusEffectById( 163 );
    player.resetMp();
    player.setLevelSync( 47 );
    TestAction smallWard( player.getAsChara(), 157, 0 );
    if( !smallWard.init() || smallWard.entry().statuses.caster.front().modifiers.front().value != 15 )
      return rangedFail( __LINE__ );
    player.setLevelSync( 0 );
    player.setLevel( thmLevel );
    Logger::info( "Element transitions, Convert, Flare, Sharpcast, Thundercloud, Enochian and Manawall passed" );

    player.setClassJob( ClassJob::Bard );
    const auto arcLevel = player.getLevel();
    player.setLevel( 60 );
    player.calculateStats();
    player.resetHp();
    player.resetMp();
    player.setTp( 1000 );
    if( player.hasStatusEffect( 868 ) || player.hasStatusEffect( 178 ) ) return rangedFail( __LINE__ );
    TestAction arrow( player.getAsChara(), 3558, 0 );
    arrow.setTargetId( enemy.getId() );
    if( !arrow.init() || arrow.checkCast() || !self( 3559 ) || !arrow.checkCast() ) return rangedFail( __LINE__ );
    TestAction aimed( player.getAsChara(), 97, 0 );
    if( !aimed.init() || !aimed.hasCastTime() ) return rangedFail( __LINE__ );
    player.addStatusEffectById( Sapphire::StatusEffect::make_StatusEffect(
      122, player.getAsChara(), player.getAsChara(), 10000, 3000 ) );
    TestAction straight( player.getAsChara(), 98, 0 );
    if( !straight.init() || straight.hasCastTime() || !shoot( 98 ) || player.hasStatusEffect( 122 ) ||
        !player.hasStatusEffect( 130 ) ) return rangedFail( __LINE__ );
    player.removeSingleStatusEffectById( 130 );
    for( auto cap : { 43, 44 } )
    {
      player.setLevelSync( cap );
      if( !self( 107 ) || !player.hasStatusEffect( 128 ) ) return rangedFail( __LINE__ );
      TestAction bow( player.getAsChara(), 97, 0 );
      auto source = player.getAsChara();
      auto foe = enemy.getAsChara();
      if( !bow.init() || bow.calcDamage( 150, true ).second != Common::TypeDamageHp )
        return rangedFail( __LINE__ );
      enemy.resetHp();
      auto builder = bow.getActionResultBuilder();
      builder->damage( source, foe, 10, Common::TypeDamageHp );
      builder->sendActionResults( { foe } );
      impact();
      if( player.hasStatusEffect( 128 ) || enemy.getMaxHp() - enemy.getHp() != ( cap == 43 ? 20 : 30 ) )
        return rangedFail( __LINE__ );
    }
    player.setLevelSync( 0 );
    if( !self( 3559 ) || player.hasStatusEffect( 865 ) || !self( 114 ) || !player.hasStatusEffect( 135 ) ||
        !self( 115 ) || player.hasStatusEffect( 135 ) || !player.hasStatusEffect( 139 ) )
      return rangedFail( __LINE__ );
    player.setMp( 1 );
    auto song = player.getStatusEffectById( 139 );
    song->onTick();
    if( player.getMp() || player.hasStatusEffect( 139 ) ) return rangedFail( __LINE__ );
    enemy.removeSingleStatusEffectById( 140 );
    enemy.resetHp();
    player.setLevel( arcLevel );
    Logger::info( "Minuet, Straighter Shot, Barrage hit counts, song switching and exhaustion passed" );
    const auto meleeFail = []( int line ) {
      Logger::error( "Melee action regression at line {}", line );
      return false;
    };
    const auto oldEnemyPos = enemy.getPos();
    const auto oldEnemyRot = enemy.getRot();
    enemy.setPos( player.getPos() + Common::Vector3{ 0.f, 0.f, 1.f }, false );
    enemy.setRot( 0.f );
    player.setClassJob( ClassJob::Monk );
    const auto pugilist = player.getLevel();
    player.setLevel( 60 );
    player.calculateStats();
    player.resetHp();
    player.setTp( 1000 );
    if( !self( 60 ) || !player.hasStatusEffect( 104 ) || !self( 63 ) || player.hasStatusEffect( 104 ) ||
        !player.hasStatusEffect( 103 ) || !self( 63 ) || player.hasStatusEffect( 103 ) )
      return meleeFail( __LINE__ );
    for( int form : { 107, 108, 109, 107 } )
      if( !self( 4262 ) || !player.hasStatusEffect( form ) ) return meleeFail( __LINE__ );
    if( Action::Monk::canUse( player, 56 ) || !shoot( 74 ) || !enemy.hasStatusEffect( 98 ) ||
        !player.hasStatusEffect( 108 ) || !self( 69 ) || !Action::Monk::canUse( player, 56 ) )
      return meleeFail( __LINE__ );
    for( auto cap : { 19, 20, 39, 40, 60 } )
    {
      player.setLevelSync( cap );
      if( !shoot( 56 ) || !player.hasStatusEffect( cap < 20 ? 111 : cap < 40 ? 112 : 113 ) ||
          player.hasStatusEffect( 107 ) ) return meleeFail( __LINE__ );
    }
    player.setLevelSync( 0 );
    if( !Action::Monk::canUse( player, 3543 ) || !shoot( 3543 ) || player.hasStatusEffect( 113 ) ||
        Action::Monk::canUse( player, 3543 ) ) return meleeFail( __LINE__ );
    player.removeSingleStatusEffectById( 110 );
    enemy.removeSingleStatusEffectById( 98 );
    for( auto spender : { 3544, 3547 } )
    {
      TestAction early( player.getAsChara(), spender, 0 );
      early.setTargetId( enemy.getId() );
      if( !early.init() || early.checkCast() ) return meleeFail( __LINE__ );
      for( auto chakra = 793; chakra <= 797; ++chakra )
        if( !self( 3546 ) || !player.hasStatusEffect( chakra ) ||
            ( chakra > 793 && player.hasStatusEffect( chakra - 1 ) ) ) return meleeFail( __LINE__ );
      player.setTp( 400 );
      if( spender == 3544 )
      {
        if( !self( 3544 ) || player.getTp() != 700 ) return meleeFail( __LINE__ );
      }
      else
      {
        TestAction kick( player.getAsChara(), 3546, 0 );
        kick.setTargetId( enemy.getId() );
        if( !kick.init() || kick.getId() != 3547 || !kick.checkCast() || !shoot( 3547 ) ) return meleeFail( __LINE__ );
      }
      if( player.hasStatusEffect( 797 ) ) return meleeFail( __LINE__ );
    }
    player.setLevel( pugilist );
    Logger::info( "Monk forms, fists, Perfect Balance, Lightning tiers, Tornado Kick and Chakra passed" );

    player.setClassJob( ClassJob::Ninja );
    const auto rogueLevel = player.getLevel();
    player.setLevel( 60 );
    player.calculateStats();
    player.resetHp();
    player.setTp( 1000 );
    if( !self( 2241 ) || !player.hasStatusEffect( 488 ) ) return meleeFail( __LINE__ );
    const auto beforeShade = player.getHp();
    hit( 5, static_cast< uint8_t >( Common::ActionType::Magical ) );
    hit( 5, static_cast< uint8_t >( Common::ActionType::Slashing ) );
    if( player.getHp() != beforeShade - 5 ) return meleeFail( __LINE__ );
    player.removeSingleStatusEffectById( 488 );
    for( const auto cap : { 27, 28, 47, 48 } )
    {
      player.setLevelSync( cap );
      TestAction goad( player.getAsChara(), 2249, 0 ), blossom( player.getAsChara(), 2254, 0 );
      goad.setTargetId( player.getId() );
      if( !goad.init() || goad.checkCast() || !blossom.init() || blossom.entry().potency != ( cap < 48 ? 60 : 110 ) ||
          goad.entry().statuses.target.at( 0 ).modifiers.at( 0 ).value != ( cap < 28 ? 20 : 30 ) )
        return meleeFail( __LINE__ );
    }
    player.setLevelSync( 0 );
    if( !self( 3567 ) || !player.hasStatusEffect( 790 ) ) return meleeFail( __LINE__ );
    TestAction dual( player.getAsChara(), 2240, 0 );
    auto ninja = player.getAsChara();
    if( !dual.init() || dual.calcDamage( 150, true ).second != Common::TypeDamageHp ) return meleeFail( __LINE__ );
    enemy.resetHp();
    dual.getActionResultBuilder()->damage( ninja, victim, 10, Common::TypeDamageHp );
    dual.getActionResultBuilder()->sendActionResults( { victim } );
    impact();
    if( player.hasStatusEffect( 790 ) || enemy.getMaxHp() - enemy.getHp() != 20 ) return meleeFail( __LINE__ );

    namespace N = Action::Ninja;
    for( uint8_t a = 1; a <= 3; ++a )
    {
      if( N::resolve( N::append( 0, a ) ) != 2265 ) return meleeFail( __LINE__ );
      for( uint8_t b = 1; b <= 3; ++b )
      {
        const auto pair = N::append( a, b );
        if( N::resolve( pair ) != ( a == b ? 2272 : 2265 + b ) ) return meleeFail( __LINE__ );
        for( uint8_t c = 1; c <= 3; ++c )
        {
          const auto triple = N::append( pair, c );
          if( N::resolve( triple ) != ( a == b || a == c || b == c ? 2272 : 2268 + c ) ||
              N::resolve( N::append( triple, 1 ) ) != 2272 ) return meleeFail( __LINE__ );
        }
      }
    }
    {
      Tests::SimulationClock::Scope timer( Common::Util::getTimeMs() + 1000 );
      player.setRecastGroup( N::MudraSlot, 0.f );
      const auto cast = [&]( uint16_t id, uint16_t expected, bool hostile = false ) {
        enemy.resetHp();
        TestAction skill( ninja, id, 0 );
        skill.setTargetId( hostile ? enemy.getId() : player.getId() );
        if( !skill.init() || skill.getId() != expected || !skill.preCheck() ) return false;
        skill.start();
        impact();
        timer.advance( 501 );
        return !skill.isInterrupted();
      };
      if( N::canUse( player, 2267 ) || !cast( 2259, 2259 ) || !cast( 2261, 2261 ) ||
          N::canUse( player, 2266 ) || !cast( 2260, 2267, true ) || player.hasStatusEffect( 496 ) ||
          player.getRecastGroup( N::MudraSlot ) < 19.f ) return meleeFail( __LINE__ );
      if( !cast( 2264, 2264 ) || player.getRecastGroup( N::MudraSlot ) || !player.hasStatusEffect( 497 ) ||
          !cast( 2259, 2259 ) || !cast( 2261, 2261 ) || !cast( 2263, 2263 ) || !cast( 2271, 2271, true ) ||
          !player.hasStatusEffect( 507 ) || player.hasStatusEffect( 497 ) || !cast( 2258, 2258, true ) ||
          player.hasStatusEffect( 507 ) || !enemy.hasStatusEffect( 638 ) ) return meleeFail( __LINE__ );
      enemy.removeSingleStatusEffectById( 638 );
      timer.advance( 20000 );
      if( !cast( 2263, 2263 ) || !cast( 2261, 2261 ) || !cast( 2259, 2259 ) || !cast( 2260, 2269 ) ||
          !player.hasStatusEffect( N::Huton ) ) return meleeFail( __LINE__ );
      player.getStatusEffectById( N::Huton )->refresh( 45000 );
      player.setLastComboActionId( 2242 );
      if( !shoot( 3563 ) || Action::Dragoon::remaining( player, N::Huton ) != 70000 ) return meleeFail( __LINE__ );
      player.setLastComboActionId( 0 );
      timer.advance( 20000 );
      if( !cast( 2259, 2259 ) || !cast( 2259, 2259 ) || !cast( 2260, 2272 ) ) return meleeFail( __LINE__ );
      timer.advance( 20000 );
      if( !cast( 2259, 2259 ) || !cast( 2240, 2240, true ) || !cast( 2260, 2272 ) ) return meleeFail( __LINE__ );
      timer.advance( 20000 );
      if( !cast( 2259, 2259 ) || !cast( 2263, 2263 ) || !cast( 2261, 2261 ) || !cast( 2260, 2270 ) ||
          !player.getAreaObject() || !player.hasStatusEffect( 501 ) || enemy.getHp() != enemy.getMaxHp() )
        return meleeFail( __LINE__ );
      player.getStatusEffectById( 501 )->onTick();
      if( enemy.getHp() == enemy.getMaxHp() || !enemy.hasStatusEffect( 502 ) ) return meleeFail( __LINE__ );
      player.removeSingleStatusEffectById( 501 );
      enemy.removeSingleStatusEffectById( 502 );
      timer.advance( 20000 );
      if( !cast( 2259, 2259 ) ) return meleeFail( __LINE__ );
      timer.advance( 5100 );
      player.updateStatusEffects();
      if( player.hasStatusEffect( 496 ) || player.getRecastGroup( N::MudraSlot ) != 20.f ) return meleeFail( __LINE__ );
      player.resetRecastGroups();
    }
    player.setLevel( rogueLevel );
    player.setLevelSync( 0 );
    player.setClassJob( ClassJob::Darkknight );
    const auto darkLevel = player.getLevel();
    player.setLevel( 60 );
    player.calculateStats();
    player.resetHp();
    player.resetMp();
    TestAction arts( player.getAsChara(), 3635, 0 );
    arts.setTargetId( player.getId() );
    if( !arts.init() || arts.checkCast() || !self( 3628 ) || !arts.checkCast() || !self( 3635 ) ||
        !self( 3634 ) || !player.hasStatusEffect( 812 ) || player.hasStatusEffect( 752 ) ) return fail( __LINE__ );
    player.setHp( 100 );
    hit( 50, static_cast< uint8_t >( Common::ActionType::Magical ) );
    if( player.getHp() != 65 ) return fail( __LINE__ );
    player.removeSingleStatusEffectById( 812 );
    if( !self( 3625 ) || !player.hasStatusEffect( 742 ) || !self( 3629 ) ||
        player.hasStatusEffect( 742 ) || !player.hasStatusEffect( 743 ) ) return fail( __LINE__ );
    if( !self( 3629 ) || !self( 3628 ) || !self( 3638 ) || !player.hasStatusEffect( 810 ) ) return fail( __LINE__ );
    hit( 100, static_cast< uint8_t >( Common::ActionType::Slashing ) );
    if( player.getHp() != 1 || player.hasStatusEffect( 810 ) || !player.hasStatusEffect( 811 ) ) return fail( __LINE__ );
    player.heal( player.getMaxHp() - 1 );
    if( !player.hasStatusEffect( 811 ) ) return fail( __LINE__ );
    player.heal( 1 );
    if( player.hasStatusEffect( 811 ) ) return fail( __LINE__ );
    Logger::info( "Dark Knight stance exclusions, Dark Arts, Dark Mind and Walking Dead passed" );
    if( !self( 3628 ) || !player.hasStatusEffect( 751 ) ) return fail( __LINE__ );
    player.setLevel( darkLevel );

    player.setClassJob( ClassJob::Astrologian );
    const auto astroLevel = player.getLevel();
    if( player.hasStatusEffect( 751 ) ) return fail( __LINE__ );
    player.setLevel( 60 );
    player.calculateStats();
    player.resetHp();
    if( !self( 3604 ) || !self( 3595 ) || !player.hasStatusEffect( 835 ) ) return fail( __LINE__ );
    if( !self( 3613 ) || !player.hasStatusEffect( 848 ) || !player.hasStatusEffect( 849 ) ||
        !player.hasStatusEffect( 956 ) ) return fail( __LINE__ );
    const auto wheelOrigin = player.getPos();
    player.setPos( wheelOrigin + Common::Vector3{ 0.1f, 0.f, 0.f }, false );
    if( player.hasStatusEffect( 848 ) ) return fail( __LINE__ );
    player.setPos( wheelOrigin, false );
    player.removeStatusEffectById( { 835, 849, 956 } );
    if( !self( 3605 ) || player.hasStatusEffect( 839 ) || !self( 3595 ) || !player.hasStatusEffect( 837 ) ||
        !self( 3605 ) ) return fail( __LINE__ );
    player.removeSingleStatusEffectById( 837 );
    {
      namespace Deck = Action::Astrologian;
      Tests::SimulationClock::Scope timer( Common::Util::getTimeMs() + 1000 );
      if( !self( 3590 ) ) return fail( __LINE__ );
      const auto first = Deck::slot( player, Deck::Drawn );
      if( first < 0 || !self( 3593 ) || Deck::slot( player, Deck::Drawn ) == first ) return fail( __LINE__ );
      const auto kept = Deck::slot( player, Deck::Drawn );
      if( !self( 3592 ) || Deck::slot( player, Deck::Held ) != kept || Deck::slot( player, Deck::Drawn ) >= 0 ||
          player.getRecastGroup( 2 ) < 29.f ) return fail( __LINE__ );
      if( Deck::canUse( player, 3590, player.getAsChara() ) ) return fail( __LINE__ );
      timer.advance( 31000 );
      if( !self( 3590 ) ) return fail( __LINE__ );
      const auto drawn = Deck::slot( player, Deck::Drawn );
      if( drawn < 0 || !self( 3592 ) || Deck::slot( player, Deck::Drawn ) != drawn ||
          !player.hasStatusEffect( 829 + kept ) || player.getRecastGroup( 3 ) < 29.f ) return fail( __LINE__ );
      if( !self( 3591 ) || !player.hasStatusEffect( drawn < 2 ? 816 : drawn < 4 ? 818 : 817 ) ) return fail( __LINE__ );
      TestAction forged( player.getAsChara(), 4401, 0 );
      forged.setTargetId( player.getId() );
      if( !forged.init() || forged.preCheck() ) return fail( __LINE__ );
      player.removeStatusEffectById( { 816, 817, 818, 829, 830, 831, 832, 833, 834 } );
      player.resetRecastGroups();
    }
    player.setLevel( astroLevel );
    Logger::info( "Astrologian sect healing, Draw, Redraw, Spread, Royal Road and card validation passed" );

    player.setClassJob( ClassJob::Machinist );
    const auto gunLevel = player.getLevel();
    player.setLevel( 60 );
    player.calculateStats();
    player.resetHp();
    player.setTp( 500 );
    const auto gunStacks = [&]( uint16_t status ) {
      auto effect = player.getStatusEffectById( status );
      return effect ? effect->getParam() : 0;
    };
    if( !self( 2867 ) || gunStacks( 862 ) != 5 || !self( 2879 ) || player.getTp() != 530 || gunStacks( 862 ) != 5 )
      return fail( __LINE__ );
    if( !self( 2880 ) || !self( 2881 ) || !self( 2876 ) || gunStacks( 853 ) != 3 ) return fail( __LINE__ );
    TestAction rapid( player.getAsChara(), 2866, 0 );
    rapid.setTargetId( enemy.getId() );
    if( !rapid.init() || rapid.hasCastTime() || rapid.recast() != 1500 || !shoot( 2866 ) ||
        !player.hasStatusEffect( 856 ) || player.hasStatusEffect( 851 ) || gunStacks( 862 ) != 4 || gunStacks( 853 ) != 2 )
      return fail( __LINE__ );
    if( !shoot( 2868 ) || !player.hasStatusEffect( 857 ) || !shoot( 2873 ) || player.hasStatusEffect( 857 ) ||
        gunStacks( 862 ) != 2 || gunStacks( 853 ) ) return fail( __LINE__ );
    TestAction grenado( player.getAsChara(), 2871, 0 );
    grenado.setTargetId( enemy.getId() );
    if( !grenado.init() ) return fail( __LINE__ );
    grenado.buildActionResults();
    impact();
    if( grenado.getHitCharas().size() < 2 || grenado.getHitChara() != enemy.getAsChara() ||
        gunStacks( 862 ) != 1 || !self( 2880 ) || player.hasStatusEffect( 858 ) ) return fail( __LINE__ );
    player.removeSingleStatusEffectById( 862 );
    {
      Tests::SimulationClock::Scope timer( Common::Util::getTimeMs() + 1000 );
      if( !shoot( 2878 ) || !enemy.hasStatusEffect( 861 ) ) return fail( __LINE__ );
      Action::ActionResult strike( player.getAsChara(), enemy.getAsChara() );
      strike.damage( 40, Common::TypeDamageHp, static_cast< uint8_t >( Common::ActionType::Piercing ) );
      strike.execute();
      if( enemy.getStatusEffectById( 861 )->total() != 40 ) return fail( __LINE__ );
      const auto before = enemy.getHp();
      timer.advance( 15001 );
      enemy.updateStatusEffects();
      if( enemy.hasStatusEffect( 861 ) || enemy.getHp() + 10 != before ) return fail( __LINE__ );
    }
    player.setLevel( gunLevel );
    Logger::info( "Machinist ammunition, procs, Gauss Barrel, Rapid Fire and Wildfire passed" );
    enemy.setPos( oldEnemyPos, false );
    enemy.setRot( oldEnemyRot );
    enemy.resetHp();
    Logger::info( "Rogue traits, Shade Shift, Duality, mudras, Kassatsu, Suiton, Trick Attack and Huton passed" );
    player.setClassJob( original );
    player.setLevelSync( sync );
    player.calculateStats();
    player.setTp( tp );
    player.setHp( hp );
    player.setMp( mp );
    Logger::info( "Shared skill ownership, trait thresholds, TP cap and Dragoon gates passed" );
    return true;
  }

  // A shared action name can hide different animations (e.g. Blood Drain).
  // Only test timelines that actually specify a monster or demihuman skeleton.
  bool testEnemyTimelines()
  {
    auto& exd = Common::Service< Data::ExdData >::ref();
    std::ifstream input( "data/enemySkills.json" );
    const auto catalogue = nlohmann::json::parse( input );
    size_t checked = 0;
    for( const auto& row : catalogue.at( "profiles" ) )
    {
      const auto base = exd.getRow< Excel::BNpcBase >( row.at( "baseId" ).get< uint32_t >() );
      if( !base )
        return false;
      for( const auto& rule : row.at( "skills" ) )
      {
        const auto id = rule.at( "actionId" ).get< uint32_t >();
        const auto action = exd.getRow< Excel::Action >( id );
        if( !action )
          return false;
        if( action->data().Timeline <= 0 )
          continue;
        const auto timeline = exd.getRow< Excel::ActionTimeline >( action->data().Timeline );
        if( !timeline )
          return false;
        const auto& path = timeline->getString( timeline->data().Filename );
        if( path.size() < 13 || path.compare( 0, 7, "mon_sp/" ) || path[ 12 ] != '/' ||
            ( path[ 7 ] != 'm' && path[ 7 ] != 'd' ) )
          continue;
        const auto model = exd.getRow< Excel::ModelChara >( base->data().Model );
        if( !model || model->data().ModelType != ( path[ 7 ] == 'm' ? 3 : 2 ) ||
            model->data().SkeletonId != std::stoi( path.substr( 8, 4 ) ) )
        {
          Logger::error( "Incompatible enemy animation {} on {} action {}", path, row.at( "enemy" ).get< std::string >(), id );
          return false;
        }
        ++checked;
      }
    }
    Logger::info( "Matched {} enemy actions to model-specific timelines", checked );
    return checked != 0;
  }

  bool testEnemyCones( Entity::Player& player, Entity::BNpc& enemy )
  {
    const auto oldPos = enemy.getPos();
    const auto oldRot = enemy.getRot();
    const auto oldFacing = player.getRot();
    const auto front = player.getPos();
    const auto origin = front - Common::Vector3{ 0.f, 0.f, 2.f };
    enemy.setPos( origin, false );
    enemy.setRot( 0.f );
    AI::EnemySkills croc;
    croc.begin( 163, 1579, 1767, 0, 35 );
    // Qarn's Caudal Swipe opens at 10.9s and repeats at the same interval.
    // Probe one AI poll before each deadline and again at the deadline.
    if( croc.ready( 100, 100, 2 ) || croc.ready( 10750, 100, 2 ) )
      return false;
    const auto swipe = croc.ready( 11000, 100, 2 );
    if( !swipe || swipe->id != 935 )
      return false;
    croc.recordCast( *swipe, 11000 );
    if( croc.ready( 21650, 100, 2 ) || croc.ready( 21900, 100, 2 ) != swipe )
      return false;
    TestAction tail( enemy.getAsChara(), swipe->id, 0 );
    tail.setTargetId( enemy.getId() );
    if( !tail.init( 0, &swipe->effects ) || tail.coversPosition( front ) ||
        !tail.coversPosition( origin - Common::Vector3{ 0.f, 0.f, 2.f } ) ||
        tail.coversPosition( origin + Common::Vector3{ 2.f, 0.f, 0.f } ) )
      return false;

    TestAction voice( enemy.getAsChara(), 1442, 0 );
    voice.setPos( origin );
    voice.setTargetId( enemy.getId() );
    if( !voice.init() || voice.coversPosition( origin ) ||
        !voice.coversPosition( origin + Common::Vector3{ 10.f, 0.f, 0.f } ) ||
        voice.coversPosition( origin + Common::Vector3{ 31.f, 0.f, 0.f } ) )
      return false;

    AI::EnemySkills basilisk;
    basilisk.begin( 147, 304, 173, 0, 49 );
    basilisk.ready( 100, 100, 2 );
    const auto opener = basilisk.ready( 4100, 100, 2 );
    if( !opener || opener->id != 497 )
      return false;
    basilisk.recordCast( *opener, 4100 );
    const auto gaze = basilisk.ready( 10100, 100, 2 );
    if( !gaze || gaze->id != 499 )
      return false;
    TestAction stone( enemy.getAsChara(), gaze->id, 0 );
    stone.setTargetId( enemy.getId() );
    if( !stone.init( 0, &gaze->effects ) || !stone.coversPosition( front ) )
      return false;
    auto affected = [&] {
      std::vector< Entity::CharaPtr > targets;
      stone.snapshotAffectedActors( targets );
      return std::find( targets.begin(), targets.end(), player.getAsChara() ) != targets.end();
    };
    player.face( origin );
    const bool facing = affected();
    player.setRot( 0.f );
    const bool turnedAway = affected();

    // Aim at the player, then have them cross behind the caster before the bar ends.
    // Even on a miss there is an animation to finish after the action slot clears.
    Tests::SimulationClock::Scope clock( Common::Util::getTimeMs() );
    enemy.setRot( 1.f );
    auto cast = Action::make_Action( enemy.getAsChara(), gaze->id, 0 );
    cast->setTargetId( player.getId() );
    cast->setPos( front );
    if( !cast->init( 0, &gaze->effects ) )
      return false;
    cast->setCastTime( 2000 );
    enemy.setCurrentAction( cast );
    cast->start();
    Network::Packets::WorldPackets::Server::ActorCastPacket omen( *cast );
    const auto behind = origin - Common::Vector3{ 0.f, 0.f, 2.f };
    player.setPos( behind, false );
    player.face( origin );
    const auto holdsAim = [&] {
      enemy.face( player.getPos() );
      return enemy.getRot() == omen.data().Dir && enemy.getRot() == 0.f;
    };
    clock.advance( cast->getDisplayedCastTime() );
    enemy.processActions();
    if( !enemy.hasAction() || !holdsAim() || !cast->coversPosition( front ) || cast->coversPosition( behind ) )
      return false;
    clock.advance( 301 );
    enemy.processActions();
    const auto& hits = cast->getHitCharas();
    if( enemy.hasAction() || cast->isInterrupted() || !holdsAim() ||
        std::find( hits.begin(), hits.end(), player.getAsChara() ) != hits.end() )
      return false;
    clock.advance( 599 );
    if( !holdsAim() )
      return false;
    clock.advance( 1 );
    enemy.face( behind );
    if( !enemy.isFacingTarget( player ) || enemy.isFacingLocked() )
      return false;

    // An interrupt has no result animation. It must release facing immediately.
    enemy.setCurrentAction( cast );
    cast->start();
    cast->interrupt();
    enemy.setCurrentAction( nullptr );
    enemy.face( behind );
    if( !enemy.isFacingTarget( player ) || enemy.isFacingLocked() )
      return false;
    Logger::info( "Directional cast heading through dodge, result animation and interrupt passed" );
    player.setPos( front, false );
    player.setRot( oldFacing );
    enemy.setPos( oldPos, false );
    enemy.setRot( oldRot );
    return facing && !turnedAway;
  }
}// namespace

bool Tests::testActionRules( Entity::Player& player, Entity::BNpc& target )
{
  const auto statusLoss = [&]( uint16_t parameter, uint32_t expected, uint32_t source )
  {
    auto packet = Network::Packets::WorldPackets::Server::makeStatusLoss( target.getId(), 50, parameter, source );
    const auto& data = packet->data();
    return packet->getSourceActor() == target.getId() && packet->ipcType() == 0x142 &&
           data.category == 21 && data.param1 == 50 && data.param2 == expected && data.param3 == source && !data.param4;
  };
  if( !statusLoss( 30, 30, 0 ) || !statusLoss( 0x8000, 0xffff8000, player.getId() ) ||
      !statusLoss( 0xffff, 0xffffffff, Common::INVALID_GAME_OBJECT_ID ) )
  {
    return false;
  }

  for( const auto killer : { player.getId(), uint32_t{ 0x1fff0000 } } )
    for( const bool periodic : { false, true } )
    {
      auto packet = Network::Packets::WorldPackets::Server::makeDefeat( target.getId(), killer, periodic );
      if( packet->getSourceActor() != target.getId() || packet->data().category != 6 ||
          packet->data().param1 != ( periodic ? Common::INVALID_GAME_OBJECT_ID : killer ) ||
          packet->data().param2 != killer || packet->data().param3 || packet->data().param4 )
        return false;
    }
  static_assert( Action::integrityDelayMs( true, 870 ) == 590 && Action::integrityDelayMs( true, 967 ) == 839 );
  static_assert( Action::integrityDelayMs( true, 120 ) == 1068 && Action::integrityDelayMs( false, 120 ) == 300 );
  static_assert( Action::integrityDelayMs( true, 556 ) == 300 );
  static_assert( Action::integrityDelayMs( true, 828 ) == 748 && Action::integrityDelayMs( false, 828 ) == 300 );
  static_assert( Action::integrityDelayMs( true, 720 ) == 2124 && Action::integrityDelayMs( false, 720 ) == 300 );
  static_assert( Action::integrityDelayMs( true, 722 ) == 808 && Action::integrityDelayMs( true, 510 ) == 737 );
  {
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    const auto hp = player.getHp();
    const auto previousEncounter = target.getBoundEncounterId();
    auto hit = std::make_shared< Action::ActionResult >( target.getAsChara(), player.getAsChara() );
    hit->damage( 1, Common::TypeDamageHp, 0 );
    Action::ActionResultList results{ hit };
    auto queue = [ & ] {
      auto task = makeActionIntegrityTask( 1, target.getAsChara(), player.getAsChara(), results,
                                           Action::integrityDelayMs( true, 870 ) );
      tasks.queueTask( task );
      tasks.update( task->getQueueTimeMs() );
      return task->getQueueTimeMs();
    };
    target.setBoundEncounterId( 711 );
    auto now = queue();
    target.setBoundEncounterId( previousEncounter );
    tasks.update( now + 590 );
    if( player.getHp() != hp )
      return false;
    // Even if a wipe rebinds both actors to the original encounter before impact,
    // a queued hit from the previous attempt must be discarded.
    now = queue();
    target.setBoundEncounterId( 711 );
    target.setBoundEncounterId( previousEncounter );
    tasks.update( now + 590 );
    const auto playerEncounter = player.getBoundEncounterId();
    now = queue();
    player.setBoundEncounterId( 712 );
    player.setBoundEncounterId( playerEncounter );
    tasks.update( now + 590 );
    if( player.getHp() != hp )
      return false;
    now = queue();
    tasks.update( now + 589 );
    if( player.getHp() != hp )
      return false;
    tasks.update( now + 590 );
    if( player.getHp() + 1 != hp )
      return false;
    player.setHp( hp );
    Logger::info( "NPC impact deadline and cancelled encounter hit passed" );
  }
  {
    AI::EnemySkills first, second;
    const auto boar = []( auto& plan ) { plan.begin( 152, 16, 15, 1136178, 20 ); };
    boar( first );
    boar( second );
    if( first.ready( 100, 100, 2 ) || second.ready( 100, 100, 2 ) )
      return false;
    auto buff = first.ready( 2100, 100, 2 );
    if( !buff || buff->id != 335 || !buff->self || buff->effects.statuses.caster.size() != 1 )
      return false;
    first.recordCast( *buff, 2100 );
    if( first.ready( 2100, 100, 2 ) || second.ready( 2100, 100, 2 ) != buff ||
        first.ready( 4100, 100, 8 ) )
      return false;
    auto charge = first.ready( 4400, 100, 2 );
    if( !charge || charge->id != 334 || charge->castMs != 2500 )
      return false;
    first.recordCast( *charge, 4400 );
    if( first.ready( 9000, 100, 2 ) )
      return false;
    auto grunt = first.ready( 9250, 40, 2 );
    if( !grunt || grunt->id != 336 || grunt->effects.statuses.target.front().id != 2 )
      return false;
    // After a long gap, the overdue charge must beat a newly available
    // low-HP grunt even though grunt comes first in the profile.
    second.recordCast( *buff, 2100 );
    if( second.ready( 12000, 40, 2 ) != charge )
      return false;
    second.recordCast( *charge, 12000 );
    if( second.ready( 16500, 40, 2 ) != grunt )
      return false;
    first.begin( 152, 16, 15, 1136178, 19 );
    if( first.ready( 10000, 50, 1 ) || first.ready( 20000, 50, 1 ) )
      return false;
    boar( first );
    if( first.ready( 20000, 100, 2 ) || first.ready( 22000, 100, 2 ) != buff )
      return false;

    // Apply the ordinary-enemy override through the real action and integrity paths.
    AI::EnemySkills maiden;
    maiden.begin( 166, 633, 276, 4090802, 28 );
    if( maiden.ready( 100, 100, 1 ) )
      return false;
    auto mist = maiden.ready( 1100, 100, 1 );
    if( !mist || mist->id != 705 || !mist->self )
      return false;
    auto previous = target.getPos();
    target.setPos( player.getPos() + Common::Vector3{ 1.f, 0.f, 0.f }, false );
    const auto hp = player.getHp();
    TestAction cast( target.getAsChara(), mist->id, 0 );
    cast.setTargetId( target.getId() );
    if( !cast.init( 0, &mist->effects ) )
      return false;
    cast.buildActionResults();
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    auto now = Common::Util::getTimeMs();
    tasks.update( now );
    tasks.update( now + 301 );
    target.setPos( previous, false );
    if( !player.hasStatusEffect( 66 ) || !player.hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) ||
        player.getHp() >= hp )
    {
      Logger::error( "Dark Mist failed: hp {} -> {}, Terror {}", hp, player.getHp(), player.hasStatusEffect( 66 ) );
      return false;
    }
    player.removeSingleStatusEffectById( 66 );
    player.setHp( hp );
    Logger::info( "Ordinary enemy skill timers, profile matching, damage and Terror passed" );
  }
  if( !testEnemyTimelines() || !testEnemyCones( player, target ) )
  {
    Logger::error( "Enemy timeline or directed cone checks failed" );
    return false;
  }
  Logger::info( "Rear Caudal Swipe and turning away from Stone Gaze passed" );
  if( !testSharedSkills( player, target ) || !testSharedStatTraits() )
    return false;
  const auto original = player.getClass();
  const auto level = player.getLevel();
  const auto changeJob = [ & ]( Common::ClassJob job ) {
    player.setClassJob( job );
    player.setLevel( level );
    player.calculateStats();
  };
  const auto use = [ & ]( uint16_t id, bool hit = true, int chance = -1 ) {
    target.resetHp();
    TestAction action( player.getAsChara(), id, 0 );
    action.setTargetId( hit ? target.getId() : Common::INVALID_GAME_OBJECT_ID );
    if( !action.init() || ( chance >= 0 && !action.setChance( static_cast< uint8_t >( chance ) ) ) )
      return false;
    action.buildActionResults();
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    const auto now = Common::Util::getTimeMs();
    tasks.update( now );
    tasks.update( now + 301 );
    return hit == ( action.getHitChara() == target.getAsChara() );
  };

  for( const auto id : { 7, 8 } )
  {
    TestAction action( player.getAsChara(), id, 0 );
    if( !action.init() || static_cast< Common::ActionCategory >( action.getActionData()->data().Category ) != Common::ActionCategory::Autoattack )
    {
      Logger::error( "Unexpected auto-attack category for action {}", id );
      return false;
    }
  }

  changeJob( Common::ClassJob::Lancer );
  {
    TestAction dive( player.getAsChara(), 96, 0 );
    dive.setTargetId( target.getId() );
    if( !dive.init() || dive.getTargetChara() != target.getAsChara() )
    {
      Logger::error( "Dragonfire Dive lost its primary target" );
      return false;
    }
    const auto previousCombo = player.getLastComboActionId();
    player.setLastComboActionId( 0 );
    if( !use( 3538 ) || target.hasStatusEffect( 725 ) )
    {
      Logger::error( "Goring Blade applied a bleed without Riot Blade" );
      return false;
    }
    player.setLastComboActionId( 15 ); // Riot Blade
    if( !use( 3538 ) )
      return false;
    auto bleed = target.getStatusEffectById( 725 );
    if( !bleed || bleed->getDuration() != 24000 || bleed->getTickEffect().first != Common::ParamModifier::TickDamage ||
        bleed->getTickEffect().second != 50 )
    {
      Logger::error( "Goring Blade combo bleed missing or incorrect" );
      return false;
    }
    target.removeSingleStatusEffectById( 725 );
    if( !use( 2248 ) || target.hasStatusEffect( 7 ) || !use( 2256 ) || !target.hasStatusEffect( 7 ) ||
        target.getStatusEffectById( 7 )->getDuration() != 1000 )
    {
      Logger::error( "Mug and Jugulate did not resolve independently" );
      return false;
    }
    target.removeSingleStatusEffectById( 7 );
    player.setLastComboActionId( 0 );
    if( !use( 87 ) || target.hasStatusEffect( 121 ) )
      return false;
    player.setLastComboActionId( 81 );
    if( !use( 87 ) || !target.hasStatusEffect( 121 ) ||
        std::abs( target.getModifier( Common::ParamModifier::PiercingResistancePercent ) - 0.9f ) > 0.001f )
      return false;
    target.removeSingleStatusEffectById( 121 );
    target.resetHp();
    player.setLastComboActionId( previousCombo );
  }
  if( !testHealingPackets() )
  {
    Logger::error( "Direct healing or drain packet mismatch" );
    return false;
  }
  Logger::info( "Direct healing, critical recovery and drain packets passed" );
  if( !testEffectPacketWire() )
  {
    Logger::error( "Mixed action result and status loss container layout mismatch" );
    return false;
  }
  Logger::info( "Mixed action result and status loss container layout passed" );
  {
    Network::Packets::WorldPackets::Server::EffectPacket result( target.getId(), target.getId(), 912 );
    Common::CalcResultParam effect{};
    effect.Value = 12;
    result.addEffect( player.getId(), effect, true );
    for( uint32_t i = 0; i < 16; ++i )
    {
      result.addEffect( player.getId() + i, effect, false );
      result.addEffect( player.getId() + i, effect, false );
    }
    if( result.data().TargetCount != 16 || result.data().MainTarget != target.getId() ||
        result.data().CalcResult[ 0 ].CalcResultCt[ 0 ].Value != 12 ||
        result.data().CalcResult[ 15 ].CalcResultTg[ 1 ].Value != 12 )
      return false;
  }
  // At level 60, 565 additional parry rating gives 20 percentage points before block and crit.
  auto pDefender = Entity::make_Player();
  pDefender->setClassJob( Common::ClassJob::Lancer );
  pDefender->setLevel( 60 );
  pDefender->setStatValue( Common::BaseParam::Parry, 354 + 565 );
  pDefender->setPos( target.getPos() + Common::Vector3{ 2.f, 0.f, 0.f }, false );
  pDefender->face( target.getPos() );
  uint32_t incoming = 100;
  if( Math::CalcStats::resolvePhysicalHit( target, *pDefender, incoming, 100, 29.99f ) != Common::TypeParry ||
      incoming != 80 || Math::CalcStats::resolvePhysicalHit( target, *pDefender, incoming, 100, 30 ) == Common::TypeParry )
    return false;

  const auto sync = player.getLevelSync();
  const auto rotation = player.getRot();
  player.face( target.getPos() );
  player.setLevel( 20 );
  player.calculateStats();
  {
    TestAction surge( player.getAsChara(), 83, 0 );
    surge.setTargetId( player.getId() );
    if( !surge.init() )
      return false;
    surge.buildActionResults();
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    const auto now = Common::Util::getTimeMs();
    tasks.update( now );
    tasks.update( now + 301 );
    if( !player.hasStatusEffect( 116 ) || !use( 7 ) || !player.hasStatusEffect( 116 ) ||
        !use( 82 ) || !player.hasStatusEffect( 116 ) )
    {
      Logger::error( "Life Surge did not survive an auto-attack and Leg Sweep" );
      return false;
    }
    auto stun = target.getStatusEffectById( 2 );
    if( !stun || stun->getDuration() != 3000 || !target.hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) ||
        !target.hasStatusEffectByFlag( Common::StatusEffectFlag::LockControl ) )
      return false;
    target.removeSingleStatusEffectById( 2 );
    const auto before = player.getHp();
    player.setHp( 1 );
    if( !use( 75, false ) || !player.hasStatusEffect( 116 ) || !use( 75 ) ||
        player.hasStatusEffect( 116 ) || player.getHp() <= 1 ||
        player.getHp() != 1 + std::min( target.getMaxHp() - target.getHp(), player.getMaxHp() / 10 ) )
    {
      Logger::error( "Life Surge heal mismatch, HP {}, damage {}", player.getHp(), target.getMaxHp() - target.getHp() );
      return false;
    }
    player.setHp( before );
    Logger::info( "Life Surge consumption, recovery cap and Leg Sweep stun passed" );
  }
  for( const auto cap : { 19, 20 } )
  {
    player.setLevelSync( cap );
    player.calculateStats();
    TestAction flurry( player.getAsChara(), 77, 0 );
    flurry.setTargetId( player.getId() );
    if( !flurry.init() )
      return false;
    flurry.buildActionResults();
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    const auto now = Common::Util::getTimeMs();
    tasks.update( now );
    tasks.update( now + 301 );
    auto pEffect = player.getStatusEffectById( 114 );
    uint32_t damage = 100;
    const auto parry = Math::CalcStats::resolvePhysicalHit( target, player, damage, 100, 30 );
    const auto enhanced = Math::CalcStats::resolvePhysicalHit( target, player, damage, 100, 70 );
    if( !pEffect || pEffect->getDuration() != 20000 || parry != Common::TypeParry ||
        ( enhanced == Common::TypeParry ) != ( cap == 20 ) )
    {
      Logger::error( "Keen Flurry parry failed at level sync {}", cap );
      return false;
    }
    player.removeSingleStatusEffectById( 114 );
    if( Math::CalcStats::resolvePhysicalHit( target, player, damage, 100, 30 ) == Common::TypeParry )
      return false;
  }
  player.setLevelSync( sync );
  player.setRot( rotation );
  player.setLevel( level );
  Logger::info( "Keen Flurry parry and enhanced trait level sync passed" );

  changeJob( Common::ClassJob::Gladiator );
  player.setLevel( 32 );
  const auto hp = player.getHp();
  for( const auto cap : { 31, 32 } )
  {
    player.setLevelSync( cap );
    player.calculateStats();
    TestAction buff( player.getAsChara(), Action::Convalescence, 0 );
    buff.setTargetId( player.getId() );
    if( !buff.init() )
      return false;
    buff.buildActionResults();
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    const auto now = Common::Util::getTimeMs();
    tasks.update( now );
    tasks.update( now + 301 );

    auto pTarget = player.getAsChara();
    for( const auto id : { 120, 57 } ) // Cure and Second Wind
    {
      player.setHp( 1 );
      Action::ActionResultBuilder builder( pTarget, id, 0.f, 0, 0 );
      builder.heal( pTarget, pTarget, 100, Common::TypeRecoverHp );
      builder.sendActionResults( { pTarget } );
      const auto queued = Common::Util::getTimeMs();
      tasks.update( queued );
      tasks.update( queued + 301 );
      const auto expected = id == 57 ? 100u : cap == 32 ? 130u : 120u;
      if( player.getHp() != 1 + expected )
      {
        Logger::error( "Recovery from action {} at level {} expected {}, got {}", id, cap, expected, player.getHp() - 1 );
        return false;
      }
    }
    player.removeSingleStatusEffectById( Action::ConvalescenceStatus );
  }
  player.setLevelSync( sync );
  player.setLevel( level );
  player.setHp( hp );
  Logger::info( "Spell recovery, ability exclusion and Convalescence level sync passed" );

  {
    Tests::SimulationClock::Scope clock( Common::Util::getTimeMs() );
    if( target.stunDurationMs( 3000, Common::Util::getTimeMs() ) != 1000 )
      return false;
    clock.advance( 60001 );
    player.setLevel( 36 );
    player.setLevelSync( 0 );
    target.resetHp();
    auto cast = Action::make_Action( target.getAsChara(), 119, 0 );
    cast->setTargetId( player.getId() );
    if( !cast->init() )
      return false;
    cast->setCastTime( 2000 );
    target.setCurrentAction( cast );
    cast->start();
    TestAction bash( player.getAsChara(), 16, 0 );
    bash.setTargetId( target.getId() );
    if( !bash.init() )
      return false;
    bash.buildActionResults();
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    const auto now = Common::Util::getTimeMs();
    tasks.update( now );
    tasks.update( now + 299 );
    if( cast->isInterrupted() || target.hasStatusEffect( 2 ) )
      return false;
    tasks.update( now + 301 );
    target.setCurrentAction( nullptr );
    const auto stun = target.getStatusEffectById( 2 );
    if( !cast->isInterrupted() || !stun || stun->getDuration() != 6000 )
    {
      Logger::error( "Shield Bash impact failed, interrupted {}, duration {}", cast->isInterrupted(), stun ? stun->getDuration() : 0 );
      return false;
    }
    for( uint32_t expected : { 3000, 1000, 0 } )
    {
      target.removeSingleStatusEffectById( 2 );
      if( !use( 16 ) )
        return false;
      auto effect = target.getStatusEffectById( 2 );
      if( ( effect ? effect->getDuration() : 0 ) != expected )
        return false;
    }
    clock.advance( 60001 );
    player.setLevelSync( 35 );
    if( !use( 16 ) || !target.hasStatusEffect( 2 ) || target.getStatusEffectById( 2 )->getDuration() != 3000 )
      return false;
    target.removeSingleStatusEffectById( 2 );
    player.setLevelSync( sync );
    player.setLevel( level );
    Logger::info( "Interrupt on impact, stun resistance, expiry and Shield Bash level sync passed" );
  }

  changeJob( Common::ClassJob::Thaumaturge );
  player.resetHp();
  if( !use( 145 ) || !target.hasStatusEffect( 3 ) || !use( 7 ) || target.hasStatusEffect( 3 ) )
  {
    Logger::error( "Sleep application or removal on damage failed" );
    return false;
  }
  TestAction ward( player.getAsChara(), 157, 0 );
  ward.setTargetId( player.getId() );
  if( !ward.init() )
    return false;
  ward.buildActionResults();
  auto& wardTasks = Common::Service< Manager::TaskMgr >::ref();
  const auto wardTime = Common::Util::getTimeMs();
  wardTasks.update( wardTime );
  wardTasks.update( wardTime + 301 );
  const auto capacity = player.getMaxHp() * ( player.getEffectiveLevel() >= 48 ? 30 : 15 ) / 100;
  const auto hit = [ & ]( uint32_t amount, Common::ActionType type ) {
    Action::ActionResult result( target.getAsChara(), player.getAsChara() );
    result.damage( amount, Common::TypeDamageHp, static_cast< uint8_t >( type ) );
    result.execute();
  };
  hit( 5, Common::ActionType::Slashing );
  hit( 10, Common::ActionType::Magical );
  if( !player.hasStatusEffect( 168 ) || player.getHp() != player.getMaxHp() - 5 ||
      player.getModifier( Common::ParamModifier::MagicBarrier ) != capacity - 10 )
    return false;
  hit( capacity, Common::ActionType::Magical );
  if( player.hasStatusEffect( 168 ) || player.getHp() != player.getMaxHp() - 15 )
    return false;
  player.setHp( hp );
  Logger::info( "Manaward physical bypass, absorption and overflow passed" );

  changeJob( Common::ClassJob::Conjurer );
  player.resetHp();
  const auto skinCapacity = player.getMaxHp() / 10;
  auto skin = [&] {
    TestAction cast( player.getAsChara(), 129, 0 );
    cast.setTargetId( player.getId() );
    if( !cast.init() )
      return false;
    cast.buildActionResults();
    auto start = Common::Util::getTimeMs();
    wardTasks.update( start );
    wardTasks.update( start + 301 );
    return player.getModifier( Common::ParamModifier::DamageBarrier ) == skinCapacity;
  };
  if( !skin() || skinCapacity < 3 )
    return false;
  hit( 2, Common::ActionType::Slashing );
  if( player.getHp() != player.getMaxHp() ||
      player.getModifier( Common::ParamModifier::DamageBarrier ) != skinCapacity - 2 || !skin() )
    return false;
  hit( skinCapacity + 3, Common::ActionType::Magical );
  if( player.hasStatusEffect( 151 ) || player.getHp() + 3 != player.getMaxHp() )
    return false;
  player.setHp( hp );
  Logger::info( "Stoneskin physical absorption, reapplication and magic overflow passed" );

  changeJob( Common::ClassJob::Monk );
  if( !use( 53 ) || !player.hasStatusEffect( 108 ) || !use( 54, false ) ||
      !player.hasStatusEffect( 108 ) || player.hasStatusEffect( 109 ) ||
      !use( 54 ) || player.hasStatusEffect( 108 ) || !player.hasStatusEffect( 109 ) ||
      !use( 56 ) || player.hasStatusEffect( 109 ) || !player.hasStatusEffect( 107 ) )
  {
    Logger::error( "Monk forms did not advance exclusively on a hit" );
    return false;
  }
  player.removeSingleStatusEffectById( 107 );

  changeJob( Common::ClassJob::Machinist );
  if( !use( 2866, true, 0 ) || player.hasStatusEffect( 856 ) ||
      !use( 2866, true, 100 ) || !player.hasStatusEffect( 856 ) ||
      !use( 2868, false, 100 ) || !player.hasStatusEffect( 856 ) || player.hasStatusEffect( 857 ) ||
      !use( 2868, true, 100 ) || player.hasStatusEffect( 856 ) || !player.hasStatusEffect( 857 ) ||
      !use( 2873 ) || player.hasStatusEffect( 857 ) || Action::ActionLut::getEntry( 2868 ).potency != 100 )
  {
    Logger::error( "Machinist readiness, consumption or per-cast data isolation failed" );
    return false;
  }
  auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
  for( const auto id : { Action::HeavyShot, Action::Maim, Action::SkullSunder, Action::StormsEye,
                         Action::StormsPath, Action::ButchersBlock } )
  {
    TestAction action( player.getAsChara(), id, 0 );
    action.setTargetId( target.getId() );
    if( !action.init() || !scripts.onStart( action ) )
    {
      Logger::error( "Missing job script for action {}", static_cast< uint16_t >( id ) );
      return false;
    }
  }

  changeJob( Common::ClassJob::Warrior );
  player.addStatusEffectById( Sapphire::StatusEffect::make_StatusEffect(
          Action::Defiance, player.getAsChara(), player.getAsChara(), 30000, 3000 ) );
  player.setLastComboActionId( 0 );
  if( !use( Action::Maim ) || player.hasStatusEffect( Action::Wrath ) )
    return false;
  TestAction maim( player.getAsChara(), Action::Maim, 0 );
  maim.init();
  player.setLastComboActionId( maim.getActionData()->data().ComboParent );
  if( !use( Action::Maim ) || !player.hasStatusEffect( Action::Wrath ) )
  {
    Logger::error( "Warrior combo did not grant Wrath through its action script" );
    return false;
  }
  player.setLastComboActionId( 0 );
  player.removeStatusEffectById( { Action::Defiance, Action::Wrath, 85 } ); // Also clear Maim's damage bonus.
  changeJob( original );

  for( const auto id : { Action::Resurrection::Raise, Action::Resurrection::Resurrect, Action::Resurrection::Ascend } )
  {
    TestAction action( player.getAsChara(), id, 0 );
    action.setTargetId( player.getId() );
    if( !action.init() || action.getActionData()->data().SelectCorpse != 1 || !scripts.onStart( action ) || action.preCheck() )
      return false;
  }
  if( !testTraitEffects( player, target ) ) return false;
  Logger::info( "Action categories, missed attacks, forms, readiness consumption, job scripts and revival checks passed" );
  return true;
}
