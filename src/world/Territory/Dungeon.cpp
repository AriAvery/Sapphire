#include "Dungeon.h"
#include "InstanceContent.h"
#include "InstanceObjectCache.h"

#include <DatCategories/InstanceObjectParser.h>

#include <Actor/EventObject.h>
#include <Actor/Player.h>
#include <Encounter/Encounter.h>
#include <Exd/ExdData.h>
#include <Manager/LootTableMgr.h>
#include <Manager/PlayerMgr.h>
#include <Manager/WarpMgr.h>
#include <Service.h>
#include <Util/UtilMath.h>
#include <Util/Util.h>
#include <xiv_offline/OfflineParty.h>

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>

namespace Sapphire::World
{
  Dungeon::Dungeon( InstanceContent& instance ) : m_instance( instance )
  {
  }

  const std::optional< Common::Vector3 >& Dungeon::getCheckpoint() const
  {
    return m_checkpoint;
  }

  std::optional< Common::Vector3 > Dungeon::entranceGoal() const
  {
    if( m_steps.empty() )
      return std::nullopt;
    // Keep the initial heading stable even after the party clears a step.
    const auto& first = m_steps.front();
    if( !first.encounters.empty() )
      if( auto fight = m_instance.getEncounter( first.encounters.front() ) )
        return fight->getArenaCenter();
    if( !first.objects.empty() )
      if( auto object = m_instance.getEObjByName( first.objects.front() ) )
        return object->getPos();
    return std::nullopt;
  }

  void Dungeon::load( const std::string& name )
  {
    const auto path = "dungeons/" + name + "/";
    std::ifstream input( "data/encounterTimelines/" + path + "route.json" );
    if( !input )
      throw std::runtime_error( "Missing dungeon route " + name );
    const auto route = nlohmann::json::parse( input );
    m_visibleObjectives = route.value( "visibleObjectives", false );
    m_scriptedDirector = route.value( "scriptedDirector", false );
    auto point = []( const auto& data ) -> Common::Vector3 {
      return { data.at( 0 ), data.at( 1 ), data.at( 2 ) };
    };
    auto object = [ & ]( const std::string& key ) {
      auto pObject = m_instance.getEObjByName( key );
      if( !pObject )
        throw std::invalid_argument( name + " missing object " + key );
      return pObject;
    };
    std::set< std::string > bindings;
    std::optional< uint8_t > previousMask;
    for( const auto& data : route.at( "steps" ) )
    {
      Step step;
      step.encounters = data.value( "encounters", std::vector< std::string >{} );
      if( data.contains( "encounter" ) )
        step.encounters.push_back( data.at( "encounter" ).get< std::string >() );
      step.objects = data.value( "objects", std::vector< std::string >{} );
      step.open = data.value( "open", std::vector< std::string >{} );
      step.optional = data.value( "optional", std::vector< std::string >{} );
      step.skipIf = data.value( "skipIf", std::string{} );
      if( step.objects.empty() == step.encounters.empty() )
        throw std::invalid_argument( name + " expected an encounter or objects" );
      auto encounters = step.encounters;
      encounters.insert( encounters.end(), step.optional.begin(), step.optional.end() );
      for( const auto& key : encounters )
      {
        const auto definition = Encounter::EncounterDefinition::load( path + key );
        if( definition.key != key || m_instance.getEncounter( key ) )
          throw std::invalid_argument( name + " invalid encounter " + key );
        for( const auto& wave : definition.waves )
        {
          if( !wave.device.empty() )
            object( wave.device );
          for( const auto& name : wave.switches )
            object( name )->setHidden( false );
        }
        m_instance.registerEncounterDefinition( definition, m_instance.getAsInstanceContent() );
      }
      for( const auto& key : step.objects )
      {
        if( !bindings.insert( key ).second )
          throw std::invalid_argument( name + " duplicate object " + key );
        // Enemy drops are created by the instance at the carrier's death position.
        if( !data.value( "dropped", false ) )
          object( key )->setHidden( !m_visibleObjectives );
      }
      if( data.contains( "lift" ) )
      {
        const auto& config = data.at( "lift" );
        Lift lift{};
        lift.step = m_steps.size();
        lift.platform = object( config.at( "platform" ) );
        lift.platform->setHidden( false );
        lift.platform->setAnimation( 4 );
        for( unsigned i = 0; i < 2; ++i )
        {
          const auto& floor = config.at( "floors" ).at( i );
          lift.floors[ i ] = { object( floor.at( "gate" ) ), object( floor.at( "call" ) ),
                               object( floor.at( "lever" ) ), point( floor.at( "center" ) ) };
          // The 3.3 lift gate objects use mask 7 to clear the entire grille.
          lift.floors[ i ].gate->setHideMask( 7 );
        }
        if( step.objects.size() != 1 || step.objects.front() != lift.floors[ 0 ].lever->getName() )
          throw std::invalid_argument( name + " lift must start with its upper cabin lever" );
        m_lifts.push_back( std::move( lift ) );
      }
      for( const auto& key : step.open )
      {
        auto pGate = object( key );
        pGate->setPermissionInvisibility( 0 );
        pGate->setCollisionEnabled( true );
      }
      if( data.contains( "destination" ) )
        step.destination = point( data.at( "destination" ) );
      if( data.contains( "checkpoint" ) )
        step.checkpoint = point( data.at( "checkpoint" ) );
      if( data.contains( "objectiveMask" ) )
      {
        // Route masks represent completed objectives. Native directors can
        // store the completed and revealed rows in different bytes.
        if( !m_scriptedDirector || data.contains( "sequence" ) )
          throw std::invalid_argument( name + " invalid objectiveMask" );
        const auto& mask = data.at( "objectiveMask" );
        if( !mask.is_number_integer() )
          throw std::invalid_argument( name + " invalid objectiveMask" );
        const auto raw = mask.is_number_unsigned() ? mask.get< uint64_t >() :
                         static_cast< uint64_t >( mask.get< int64_t >() );
        if( raw < 1 || raw > 255 )
          throw std::invalid_argument( name + " invalid objectiveMask" );
        const auto value = static_cast< uint8_t >( raw );
        if( previousMask && ( ( value & *previousMask ) != *previousMask || value == *previousMask ) )
          throw std::invalid_argument( name + " objectiveMask must be a strict superset" );
        previousMask = value;
        step.sequence = value;
      }
      else if( data.contains( "sequence" ) )
      {
        // Generic routes write progression into byte zero, which can instead
        // hold a script's inventory count or objective bitmask.
        if( m_scriptedDirector )
          throw std::invalid_argument( name + " mixes route progression with scripted director variables" );
        step.sequence = data.at( "sequence" ).get< uint8_t >();
      }
      m_steps.push_back( std::move( step ) );
    }
    // The 3.3 client reserves forty independent treasure object slots.
    if( route.at( "treasure" ).size() > 40 )
      throw std::invalid_argument( name + " exceeds the treasure object limit" );
    std::set< uint32_t > layouts;
    for( const auto& reward : route.at( "treasure" ) )
    {
      Treasure treasure{};
      const bool onEntry = reward.value( "availableOnEntry", false );
      if( onEntry == reward.contains( "encounter" ) )
        throw std::invalid_argument( name + " requires exactly one treasure unlock condition" );
      treasure.encounter = reward.value( "encounter", std::string{} );
      treasure.objective = reward.value( "objective", std::string{} );
      if( reward.contains( "directItem" ) == reward.contains( "table" ) )
        throw std::invalid_argument( name + " requires either a direct item or a loot table" );
      if( reward.contains( "directItem" ) )
      {
        treasure.directItem = reward.at( "directItem" );
        if( !treasure.directItem || !Common::Service< Data::ExdData >::ref().getRow< Excel::Item >( treasure.directItem ) )
          throw std::invalid_argument( name + " invalid direct treasure item" );
      }
      else
      {
        treasure.table = reward.at( "table" );
        if( !Common::Service< Manager::LootTableMgr >::ref().getLootTableByName( treasure.table ) )
          throw std::invalid_argument( name + " invalid loot table " + treasure.table );
      }
      treasure.layoutId = reward.at( "layoutId" );
      auto& cache = Common::Service< InstanceObjectCache >::ref();
      auto pLayout = cache.getTreasure( m_instance.getTerritoryTypeId(), treasure.layoutId );
      if( !pLayout || !pLayout->header.BaseId || !layouts.insert( treasure.layoutId ).second ||
          ( !onEntry && ( treasure.encounter.empty() || !m_instance.getEncounter( treasure.encounter ) ) ) )
        throw std::invalid_argument( name + " invalid treasure " + treasure.encounter );

      const auto& transform = pLayout->header.Transformation;
      const auto& pos = transform.Translation;
      const auto& rot = transform.Rotation;
      treasure.baseId = pLayout->header.BaseId;
      treasure.position = { pos.x, pos.y, pos.z };
      treasure.rotation = Common::Util::eulerToDirection( { rot.x, rot.y, rot.z } );
      m_treasure.push_back( std::move( treasure ) );
    }
    if( !m_steps.empty() )
    {
      // Guildhests finish through the duty UI and have no exit or shortcut objects.
      if( auto pExit = m_instance.getEObjByName( "Exit" ) )
        pExit->setHidden( true );
      if( auto pShortcut = m_instance.getEObjByName( "Shortcut" ) )
        pShortcut->setHidden( true );
      // Stone Vigil hides every row until its visibility mask is sent.
      if( m_instance.getInstanceContentId() == 11 )
        m_instance.setVar( 1, 1 );
      initObjectives();
      for( auto& lift : m_lifts )
        setLiftControls( lift );
      beginStep();
    }
  }

  void Dungeon::beginStep()
  {
    m_used.clear();
    if( m_step == m_steps.size() )
    {
      if( auto pExit = m_instance.getEObjByName( "Exit" ) )
        pExit->setPermissionInvisibility( 0 );
      if( !m_scriptedDirector )
        m_instance.setVar( 0, 255 );
      m_instance.setState( InstanceContentState::DutyFinished );
      return;
    }
    auto& step = m_steps[ m_step ];
    for( auto& lift : m_lifts )
      if( lift.step == m_step )
        setLiftControls( lift );
    if( !step.skipIf.empty() && m_completed.count( step.skipIf ) )
    {
      finishStep();
      return;
    }
    for( const auto& key : step.optional )
    {
      m_optional.insert( key );
      m_instance.getEncounter( key )->init();
    }
    if( !m_visibleObjectives )
      for( const auto& key : step.objects )
        if( auto object = m_instance.getEObjByName( key ) )
          object->setPermissionInvisibility( 0 );
    for( const auto& key : step.encounters )
      m_instance.getEncounter( key )->init();
  }

  void Dungeon::finishStep()
  {
    auto& step = m_steps[ m_step ];
    m_partyDestination.reset();
    if( m_instance.getInstanceContentId() == 30 && !step.encounters.empty() )
    {
      // The fleeing and captive tonberries have independent HUD counters.
      const auto& key = step.encounters.front();
      if( key == "FleeingTonberries" || key == "SilverscalesStabler" || key == "TonberryRefuge" )
        m_instance.setVar( 1, m_instance.getDirectorVar( 1 ) + 1 );
    }
    for( const auto& key : step.open )
      openGate( key );
    if( step.sequence )
    {
      const auto completed = *step.sequence;
      switch( m_instance.getInstanceContentId() )
      {
        case 11:
          // Reveal the next row as soon as the preceding boss dies.
          m_instance.setVar( 1, ( ( completed << 1 ) | 1 ) & 7 );
          m_instance.setVar( 0, completed );
          break;
        case 13:
          // The Grand Hall row is always visible. Subsequent rows are
          // unlocked by bits 0..2 in byte 2. Byte 3 checks them off.
          m_instance.setVar( 2, completed & 7 );
          m_instance.setVar( 3, completed );
          break;
        default:
          m_instance.setVar( 0, completed );
          break;
      }
    }
    if( step.checkpoint )
    {
      m_checkpoint = step.checkpoint;
      if( auto pShortcut = m_instance.getEObjByName( "Shortcut" ) )
        pShortcut->setPermissionInvisibility( 0 );
    }
    // An encounter can end on a different floor from the next fight.
    // Object destinations remain individual, repeatable interactions.
    if( step.destination && !step.encounters.empty() )
      for( const auto& [ id, player ] : m_instance.getPlayers() )
        if( m_instance.isPlayerBound( id ) && player->isAlive() )
          Common::Service< Manager::WarpMgr >::ref().requestWarp( *player, Common::WARP_TYPE_NORMAL_POS,
                                                                  *step.destination, player->getRot() );
    ++m_step;
    beginStep();
  }

  void Dungeon::update( uint64_t tickCount )
  {
    updateLoot( tickCount );
    updateLifts( tickCount );
    if( !m_valePods.empty() && m_instance.getState() == InstanceContentState::DutyInProgress )
      updateValePods();
    if( m_instance.getInstanceContentId() == 11 )
      updateVigilAmbushes( tickCount );
    if( m_instance.getInstanceContentId() == 8 && m_completed.count( "RunstopGutgate" ) )
      updatePathfinders();
    if( m_instance.getInstanceContentId() == 13 )
    {
      updateTerminals( tickCount );
      updateDarkhold( tickCount );
    }
    if( m_instance.getInstanceContentId() == 29 )
      updateYggr( tickCount );
    for( auto it = m_optional.begin(); it != m_optional.end(); )
    {
      auto fight = m_instance.getEncounter( *it );
      updateObjectives( *it, tickCount );
      fight->update( tickCount );
      if( fight->getStatus() == Encounter::EncounterStatus::SUCCESS )
        it = m_optional.erase( it );
      else
        ++it;
    }
    if( m_step < m_steps.size() && !m_steps[ m_step ].encounters.empty() )
    {
      bool complete = true;
      for( const auto& key : m_steps[ m_step ].encounters )
      {
        auto pEncounter = m_instance.getEncounter( key );
        updateObjectives( key, tickCount );
        pEncounter->update( tickCount );
        if( m_instance.getInstanceContentId() == 5 )
          updateVale( key, tickCount );
        if( m_instance.getInstanceContentId() == 20003 && key == "Garuda" )
          updateGaruda( tickCount );
        if( m_instance.getInstanceContentId() == 20007 && key == "Rhitahtyn" )
          updateWestwind( tickCount );
        if( m_instance.getInstanceContentId() == 20013 && key == "UltimaWeapon" )
          updateUltima( tickCount );
        if( m_instance.getInstanceContentId() == 37 && key == "Tioman" )
          updateTioman( tickCount );
        if( m_instance.getInstanceContentId() == 11 )
        {
          if( key == "ChudoYudo" )
            updateChudoYudo( tickCount );
          else if( key == "Koshchei" )
            updateKoshchei( tickCount );
          else if( key == "Isgebind" )
            updateIsgebind( tickCount );
        }
        if( m_instance.getInstanceContentId() == 12 && key == "GiantTunnelWorm" )
          updateTunnelWorm( tickCount );
        if( m_instance.getInstanceContentId() == 1 && key == "Graffias" )
          updateGraffias( tickCount );
        if( m_instance.getInstanceContentId() == 6 && key == "Amandine" )
          updateAmandine( tickCount );
        if( m_instance.getInstanceContentId() == 8 )
          updateBrayflox( key, tickCount );
        if( pEncounter->getStatus() != Encounter::EncounterStatus::SUCCESS )
          complete = false;
      }
      if( complete )
        finishStep();
    }
    if( m_doomDeadline )
      updateDoom( tickCount );
    unlockTreasure();
  }

  void Dungeon::setLiftControls( Lift& lift )
  {
    // Spawn the car already docked upstairs. The sealed door gates access,
    // and useLift checks route progress before accepting either control.
    const bool ready = !lift.arrival;
    for( unsigned i = 0; i < 2; ++i )
    {
      const auto& floor = lift.floors[ i ];
      const bool docked = ready && lift.floor == i;
      const auto doorState = docked ? eDoorState::Open : eDoorState::Closed;
      if( floor.gate->getState() != doorState )
        floor.gate->setState( doorState );
      floor.gate->setBarrier( !docked );
      floor.lever->setHidden( !docked );
      floor.call->setHidden( !ready );
    }
  }

  bool Dungeon::useLift( Entity::Player& player, Entity::EventObject& object )
  {
    for( auto& lift : m_lifts )
    {
      const auto& from = lift.floors[ lift.floor ];
      const bool inside = from.lever.get() == &object;
      const bool atLanding = from.call.get() == &object;
      if( !inside && !atLanding && lift.floors[ 1 - lift.floor ].call.get() != &object )
        continue;
      if( lift.arrival || m_step < lift.step )
        return true;

      // A call from the other floor brings the car without moving the caller.
      // At the docked floor the outside switch also lets a player board if
      // the client has kept the gate collision or failed to draw the cabin lever.
      if( atLanding )
      {
        player.setPos( from.center, true, true );
        lift.boardedAtLanding = player.getAsPlayer();
      }
      auto board = [ & ]( Entity::Player& rider ) {
        auto delta = rider.getPos() - from.center;
        if( std::abs( delta.y ) > 3.f || std::abs( delta.x ) > 3.6f || std::abs( delta.z ) > 3.6f )
          return false;
        lift.riders.emplace_back( rider.getAsPlayer() );
        return true;
      };
      if( ( inside || atLanding ) && !board( player ) )
        return true;
      for( const auto& [ id, rider ] : m_instance.getPlayers() )
        if( rider.get() != &player && m_instance.isPlayerBound( id ) )
          board( *rider );

      lift.arrival = Common::Util::getTimeMs() + 10000;
      setLiftControls( lift );
      // elev3 SGSettings slots are up, down, parked above, parked below.
      lift.platform->setAnimation( lift.floor ? 1 : 2 );
      return true;
    }
    return false;
  }

  void Dungeon::updateLifts( uint64_t now )
  {
    for( auto& lift : m_lifts )
    {
      if( !lift.arrival || now < lift.arrival )
        continue;
      lift.arrival = 0;
      lift.floor = 1 - lift.floor;
      lift.platform->setAnimation( lift.floor ? 8 : 4 );
      setLiftControls( lift );
      const auto& landing = lift.floors[ lift.floor ];
      const auto& center = landing.center;
      for( const auto& weak : lift.riders )
      {
        auto rider = weak.lock();
        if( !rider || rider->getTerritoryId() != m_instance.getGuId() || !m_instance.isPlayerBound( rider->getId() ) )
          continue;
        auto position = rider->getPos();
        if( std::abs( position.x - center.x ) > 4.f || std::abs( position.z - center.z ) > 4.f )
          continue;
        if( rider == lift.boardedAtLanding.lock() )
        {
          // Step out on the landing beside the switch, clear of the gate.
          const auto& call = landing.call->getPos();
          auto exit = center;
          if( std::abs( call.x - center.x ) > std::abs( call.z - center.z ) )
            exit.x = call.x;
          else
            exit.z = call.z;
          rider->setPos( exit, true, true );
          OfflineParty::rideLift( *rider, exit );
          continue;
        }
        // The moving platform normally carries the client. Correct stale height
        // without starting a zone transfer or losing the rider's place in the car.
        if( std::abs( position.y - center.y ) > 1.f )
        {
          position.y = center.y;
          rider->setPos( position, true, true );
        }
        OfflineParty::rideLift( *rider, center );
      }
      lift.riders.clear();
      lift.boardedAtLanding.reset();
      if( lift.floor && m_step == lift.step )
        finishStep();
    }
  }

  bool Dungeon::finalEncounterActive() const
  {
    if( m_step + 1 != m_steps.size() )
      return false;
    for( const auto& key : m_steps[ m_step ].encounters )
      if( auto fight = m_instance.getEncounter( key ); fight && fight->getStatus() == Encounter::EncounterStatus::ACTIVE )
        return true;
    return false;
  }

  bool Dungeon::isCurrentObjective( const std::string& name ) const
  {
    if( m_step >= m_steps.size() || m_used.count( name ) )
      return false;
    // The side cell can still be opened after the party unlocks the Grand Hall.
    if( m_instance.getInstanceContentId() == 13 && name == "MagitekterminalI" )
      return !m_completed.count( "CellGate" );
    const auto& objects = m_steps[ m_step ].objects;
    return std::find( objects.begin(), objects.end(), name ) != objects.end();
  }

  void Dungeon::interact( Entity::Player& player, Entity::EventObject& object )
  {
    if( !m_instance.isPlayerBound( player.getId() ) || player.getTerritoryId() != m_instance.getGuId() ||
        !player.isAlive() || object.getPermissionInvisibility() || Common::Util::distance( player.getPos(), object.getPos() ) > 7.f )
      return;

    const auto name = object.getName();
    if( name == "Exit" && m_instance.getState() == InstanceContentState::DutyFinished )
    {
      Common::Service< Manager::PlayerMgr >::ref().onExitInstance( player );
      return;
    }
    if( m_instance.getState() != InstanceContentState::DutyInProgress || m_step == m_steps.size() )
      return;
    if( m_instance.getInstanceContentId() == 5 && object.getBaseId() == 2000778 )
    {
      eatFruit( player, object );
      return;
    }
    auto move = [ & ]( const Common::Vector3& target ) {
      Common::Service< Manager::WarpMgr >::ref().requestWarp( player, Common::WARP_TYPE_NORMAL_POS, target, player.getRot() );
    };
    if( name == "Shortcut" && m_checkpoint && !player.isInCombat() )
    {
      move( *m_checkpoint );
      return;
    }
    // A one-way passage stays available to players behind the first traveler.
    for( size_t i = 0; i < m_step; ++i )
    {
      const auto& passage = m_steps[ i ];
      if( passage.destination && passage.objects.size() == 1 && passage.objects.front() == name )
      {
        move( *passage.destination );
        return;
      }
    }
    auto& step = m_steps[ m_step ];
    if( useLift( player, object ) || interactObjective( player, object ) )
      return;
    if( !step.encounters.empty() )
    {
      for( const auto& key : step.encounters )
        if( m_instance.getEncounter( key )->activateDevice( name, &player ) )
          break;
      return;
    }
    if( !isCurrentObjective( name ) )
      return;
    m_used.insert( name );
    if( m_instance.getInstanceContentId() == 30 && ( name == "Asylumcell" || name == "Asylumcell_1" ) )
      m_instance.setVar( 3, static_cast< uint8_t >( m_used.size() ) );
    if( !step.destination || step.objects.size() != 1 )
      object.setHidden( true );
    if( m_used.size() == step.objects.size() )
    {
      if( step.destination )
        move( *step.destination );
      finishStep();
    }
  }
}// namespace Sapphire::World
