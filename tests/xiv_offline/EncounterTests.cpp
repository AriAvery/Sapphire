#include "TestSuites.h"
#include <Territory/DutyVictory.h>
#include <Territory/DutyIntro.h>
#include "SimulationClock.h"
#include "MonsterRewards.h"
#include <Util/UtilMath.h>
#include "Action/Action.h"
#include "Action/ActionResult.h"
#include "Action/NpcTiming.h"

#include <Actor/Player.h>
#include <Network/PacketWrappers/PlayerSetupPacket.h>
#include <Database/DatabaseDef.h>
#include <ContentFinder/GuildhestRewards.h>
#include <Inventory/Item.h>
#include <Actor/BNpc.h>
#include <Actor/CombatDamage.h>
#include <AI/Controller/Controller.h>
#include <AI/Fsm/StateResumePath.h>
#include <AI/DungeonHazard.h>
#include <AI/EnemySkills.h>
#include <Logging/Logger.h>
#include <Service.h>
#include <Util/Util.h>
#include <Actor/EventObject.h>
#include <DatCategories/InstanceObject.h>
#include <Encounter/Encounter.h>
#include <Encounter/TimelinePack.h>
#include <Encounter/TimelineActor.h>
#include <Encounter/Timepoint.h>
#include <Territory/InstanceObjectCache.h>
#include <DatCategories/InstanceObjectParser.h>
#include <Exd/ExdData.h>
#include <Manager/ActionMgr.h>
#include <Manager/EventMgr.h>
#include <Manager/PlayerMgr.h>
#include <xiv_offline/OfflineParty.h>
#include <xiv_offline/OfflineRules.h>
#include <xiv_offline/Palace.h>
#include <xiv_offline/PalaceItems.h>
#include <Manager/TaskMgr.h>
#include <Manager/WarpMgr.h>
#include <Manager/TerritoryMgr.h>
#include <Navi/NaviProvider.h>
#include <xiv_offline/CompanionNavigation.h>
#include <Actor/AreaObject.h>
#include <Network/PacketWrappers/NpcSpawnPacket.h>
#include <Territory/HowlingEye.h>
#include <Network/PacketWrappers/ActorCastPacket.h>
#include <Network/PacketWrappers/InitZonePacket.h>
#include <Network/GameConnection.h>
#include <Network/PacketWrappers/LootPacket.h>
#include <Network/PacketWrappers/BattleTalkPacket.h>
#include <cstring>
#include <Network/Hive.h>
#include <Script/ScriptMgr.h>
#include <Notifications/InstanceEvents.h>
#include <StatusEffect/StatusEffect.h>
#include <Territory/InstanceContent.h>
#include <Territory/Dungeon.h>
#include <Manager/LootTableMgr.h>
#include <fstream>

using namespace Sapphire;
using namespace Sapphire::World;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

namespace Sapphire::World::Tests
{
  static bool testBattleTalk( const nlohmann::json& duty )
  {
    using namespace Sapphire::World::Encounter;
    std::unordered_map< std::string, TimelineActor > actors;
    actors[ "Mage" ].setTypeBNpc( "Mage", 3854784 );
    auto step = duty.at( "director" ).at( "phases" ).at( 3 ).at( "schedules" ).front().at( "timepoints" ).front();
    std::vector< uint32_t > args;
    for( size_t count = 0; count <= 8; ++count )
    {
      step[ "data" ][ "params" ] = args;
      Timepoint point;
      point.from_json( step, actors, 0 );
      auto pTalk = std::dynamic_pointer_cast< TimepointDataBattleTalk >( point.getData() );
      if( !pTalk || pTalk->m_talkerRef != "Mage" || pTalk->m_params != args )
        return false;

      const auto bytes = makeBattleTalk( 0x10000003, pTalk->m_battleTalkId, 0x8006000C, pTalk->m_kind,
                                         pTalk->m_nameId, 0x50000001, pTalk->m_length, pTalk->m_params )->getContent();
      const size_t capacity = count <= 2 ? 2 : count <= 4 ? 4 : 8;
      // DX9 dispatcher 0xF3EB8F. Offsets include the IPC header.
      if( bytes.size() < 0x34 + capacity * 4 )
        return false;
      const auto word = [ & ]( size_t offset ) {
        uint32_t value;
        std::memcpy( &value, bytes.data() + offset, sizeof( value ) );
        return value;
      };
      if( bytes[ 2 ] != ( count <= 2 ? 0x63 : count <= 4 ? 0x64 : 0x65 ) || bytes[ 3 ] != 2 ||
          word( 0x10 ) != 0x8006000C || word( 0x18 ) != 0x50000001 || word( 0x1C ) ||
          bytes[ 0x20 ] != 2 || word( 0x24 ) != 617 || word( 0x28 ) != 173 ||
          word( 0x2C ) != 3500 || bytes[ 0x30 ] != count )
        return false;
      for( size_t i = 0; i < capacity; ++i )
        if( word( 0x34 + i * 4 ) != ( i < count ? args[ i ] : 0 ) )
          return false;
      args.push_back( static_cast< uint32_t >( count * 12345 ) );
    }
    step[ "data" ][ "params" ] = args;
    try
    {
      Timepoint().from_json( step, actors, 0 );
      return false;
    } catch( const std::invalid_argument& )
    {
      Logger::info( "Battle talk speaker, director, dialogue row and 0-8 arguments passed" );
      return true;
    }
  }

  bool testEncounterDefinitions()
  {
    using namespace Sapphire::World::Encounter;
    for( const auto& path : { "dungeons/sastasha/Reef", "dungeons/sastasha/Chopper", "dungeons/sastasha/Madison", "dungeons/sastasha/Madison2",
                              "dungeons/sastasha/Denn", "trials/IfritNormal" } )
    {
      try
      {
        auto def = EncounterDefinition::load( path );
        auto pTimeline = TimelinePack::createTimelinePack( path );
        if( !pTimeline || def.version != 31 || def.participants.empty() )
          return false;
        if( def.key == "Denn" && ( def.objectBindings.at( "EntranceWall" ) != "sgpl_s1d1_bosswall" ||
                                   !def.participants.at( 1 ).timelineOnly || def.lifecycle.at( "onReset" ).size() != 4 ) )
          return false;
        if( def.key == "Ifrit" && ( pTimeline->getSubActorNames( 4126284 ).size() != 19 || !pTimeline->getSubActorNames( 4126276 ).empty() ) )
          return false;
      } catch( const std::exception& e )
      {
        Logger::error( "Failed to load encounter {}: {}", path, e.what() );
        return false;
      }
    }

    std::ifstream input( "data/encounterTimelines/dungeons/navel/Titan.json" );
    auto trial = nlohmann::json::parse( input );
    std::ifstream guardian( "data/encounterTimelines/questbattles/ToGuardaGuardian.json" );
    const auto duty = nlohmann::json::parse( guardian );
    if( !testBattleTalk( duty ) )
      return false;
    const auto parsedDuty = EncounterDefinition::parse( duty, "guardian" );
    if( parsedDuty.actions.at( 619 ).front().rotation != std::vector< uint32_t >{ 53, 54, 56 } ||
        parsedDuty.dutySupport.at( Common::Role::Healer ).missingHpRegen ||
        parsedDuty.dutySupport.at( Common::Role::Tank ).damageTaken )
      return false;
    for( const auto& patch : { R"({"rotation":[]})", R"({"rotation":[0]})", R"({"rotation":[1],"once":true})",
                               R"({"rotation":[1],"actionId":1})", R"({"initialDelayMs":-1})",
                               R"({"target":"unknown"})", R"({"target":"randomPlayer","targetSelf":true})" } )
    {
      auto broken = duty;
      auto& rule = broken.at( "ambientActions" ).front();
      rule.erase( "actionId" );
      rule[ "rotation" ] = { 53, 54, 56 };
      rule.update( nlohmann::json::parse( patch ) );
      try
      {
        EncounterDefinition::parse( broken, "invalid rotation" );
        return false;
      } catch( const std::invalid_argument& )
      {
      }
    }

    const auto parsedTrial = EncounterDefinition::parse( trial, "navel" );
    for( const auto& rule : parsedTrial.actions.at( 1801 ) )
    {
      const auto action = rule.rotation.front();
      if( rule.randomPlayer != ( action == 650 || action == 973 || action == 645 ) )
        return false;
    }

    // Check active casts on both sides of each jump and the heart break.
    // Offsets are measured from the first eligible tick, in milliseconds.
    using Beat = std::array< uint32_t, 3 >; // offset, action, period
    const auto checkTitanSchedule = [&]( uint32_t hp, uint32_t waves, const std::vector< Beat >& expected ) {
      std::vector< Beat > schedule;
      for( const auto& rule : parsedTrial.actions.at( 1801 ) )
      {
        if( rule.once || hp < rule.hpMin || hp > rule.hpMax || waves < rule.afterWave ||
            ( rule.untilWave && waves >= rule.untilWave ) )
          continue;
        if( rule.rotation.size() != 1 || !rule.initialDelayMs )
          return false;
        schedule.push_back( { *rule.initialDelayMs, rule.rotation.front(), rule.cooldownMs } );
      }
      std::sort( schedule.begin(), schedule.end() );
      if( schedule != expected )
        Logger::error( "Titan rotation mismatch at {}% HP after {} waves", hp, waves );
      return schedule == expected;
    };
    if( !checkTitanSchedule( 81, 0, { { 5000, 641, 14000 }, { 7000, 642, 18000 }, { 16000, 642, 18000 } } ) ||
        !checkTitanSchedule( 80, 0, { { 5300, 650, 18000 }, { 13600, 641, 18000 }, { 17700, 642, 18000 } } ) ||
        !checkTitanSchedule( 50, 0, { { 9000, 645, 41000 }, { 14500, 650, 41000 },
                                      { 22500, 641, 41000 }, { 26500, 642, 41000 } } ) ||
        !checkTitanSchedule( 50, 1, { { 11300, 650, 30100 }, { 19700, 641, 30100 }, { 21700, 973, 30100 },
                                      { 29900, 642, 30100 }, { 31100, 642, 30100 }, { 36700, 645, 30100 } } ) )
      return false;

    // Wave gates are one-based. A rule cannot start and end at the same break.
    for( const auto& patch : { R"({"untilWave":0})", R"({"untilWave":2})", R"({"afterWave":1,"untilWave":1})" } )
    {
      auto invalid = trial;
      invalid.at( "actions" ).back().update( nlohmann::json::parse( patch ) );
      try
      {
        EncounterDefinition::parse( invalid, "invalid wave gate" );
        return false;
      } catch( const std::invalid_argument& )
      {
      }
    }

    // Use a unique player-targeted rule, independent of the order of the boss and gaol rules.
    trial.at( "actions" ).push_back( { { "nameId", 1801 }, { "actionId", 53 }, { "cooldownMs", 10000 }, { "range", 6 } } );
    auto& party = trial.at( "actions" ).back()[ "party" ];
    for( const auto& [ name, response ] : { std::pair{ "stack", PartyResponse::Stack },
                                            std::pair{ "spread", PartyResponse::Spread },
                                            std::pair{ "cover", PartyResponse::Cover } } )
    {
      party = { { "response", name }, { "radius", 5.f } };
      auto parsed = EncounterDefinition::parse( trial, "test" );
      if( parsed.actions.at( 1801 ).back().party.response != response )
        return false;
    }
    party = { { "response", "stack" }, { "radius", -1.f } };
    try
    {
      EncounterDefinition::parse( trial, "test" );
      return false;
    } catch( const std::exception& )
    {
    }

    std::unordered_map< std::string, TimelineActor > actors;
    actors[ "Owner" ].setTypeBNpc( "Owner", 1 );
    actors[ "Child" ].setTypeBNpc( "Child", 2 );
    actors[ "Child" ].m_spawnTemplate = true;
    for( const auto count : { -1, 0, 5 } )
    {
      nlohmann::json step = { { "type", "bNpcSpawner" }, { "data", { { "spawnActor", "Child" }, { "count", count }, { "maxCount", 4 } } } };
      try
      {
        Timepoint().from_json( step, actors, 1 );
        return false;
      } catch( const std::invalid_argument& )
      {
        // Invalid waves must fail before spawning any actors.
      }
    }

    std::ifstream file( "data/encounterTimelines/trials/IfritNormal.json" );
    auto invalid = nlohmann::json::parse( file );
    invalid[ "actors" ][ 2 ][ "subactors" ][ 0 ][ "name" ] = "Ifrit";
    try
    {
      EncounterDefinition::parse( invalid, "duplicate" );
      return false;
    } catch( const std::invalid_argument& )
    {
      Logger::info( "Version 31 definitions, ordered subactors and duplicate rejection passed" );
    }
    return true;
  }

  static bool testSastashaClams( InstanceContent& instance )
  {
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    const auto start = Common::Util::getTimeMs();
    auto advance = [ & ]( uint64_t elapsed ) { scripts.onInstanceUpdate( instance, start + elapsed ); };
    constexpr uint32_t clamLayouts[] = { 3637470, 3637472, 3637473, 3637474, 3637475, 3637476 };
    for( const auto layout : clamLayouts )
    {
      auto pClam = instance.getActiveBNpcByLayoutId( layout );
      if( !pClam || !pClam->isAlive() || pClam->getSubActorCount() != 0 || !pClam->hasFlag( Entity::Untargetable ) )
        return false;
    }

    auto pClam = instance.getActiveBNpcByLayoutId( 3637470 );
    auto pShell = instance.getEObjByName( "Giantclam" );
    advance( 0 );
    pClam->takeDamage( 1, false );
    // SGSettings slot order in sgbg_s1d1_p1_shel1.sgb is 7, 8, 5, 4, 6.
    constexpr uint32_t closed = 2 | 8; // Close and stop the glow.
    constexpr uint32_t open = 1 | 4 | 16; // Open, glow and pulse.
    if( !pShell || pClam->getHp() != 319 || pShell->getAnimation() != closed )
      return false;

    // Count actual living actors by owner, independently of the spawner's slot bookkeeping.
    auto seekers = []( const Entity::BNpcPtr& pOwner ) {
      std::set< Entity::BNpcPtr > result;
      for( const auto& pActor : pOwner->getInRangeActors() )
      {
        auto pSeeker = pActor->getAsBNpc();
        if( pSeeker && pSeeker->isAlive() && pSeeker->getBNpcNameId() == 1209 && pSeeker->getTriggerOwnerId() == pOwner->getId() )
          result.insert( pSeeker );
      }
      return result;
    };

    advance( 2000 );
    pClam->takeDamage( 1, false );
    if( seekers( pClam ).size() != 2 || pClam->hasFlag( Entity::Untargetable ) || pClam->getHp() != 318 || pShell->getAnimation() != open )
      return false;

    for( const auto& pSeeker : seekers( pClam ) )
      if( pSeeker->getMaxHp() != 80 || pSeeker->getAutoAttackId() || pSeeker->getCombatRange() != 20.f ||
          monsterBaseExp( *pSeeker ) != 105 )
        return false;

    advance( 8999 );
    if( pClam->hasFlag( Entity::Untargetable ) || pShell->getAnimation() != open ||
        pClam->getInvincibilityType() != Common::InvincibilityNone )
      return false;
    advance( 9000 );
    pClam->takeDamage( 318, false );
    if( !pClam->hasFlag( Entity::Untargetable ) || pShell->getAnimation() != closed || pClam->getHp() != 318 )
      return false;

    // All six clams have opened once. The spawner places each pair independently of subactors.
    for( const auto layout : clamLayouts )
    {
      const auto wave = seekers( instance.getActiveBNpcByLayoutId( layout ) );
      if( wave.size() != 2 || Common::Util::distance( ( *wave.begin() )->getPos(), ( *wave.rbegin() )->getPos() ) < 1.f )
        return false;
    }
    advance( 12999 );
    if( seekers( pClam ).size() != 2 || !pClam->hasFlag( Entity::Untargetable ) )
      return false;
    advance( 13000 );
    const auto full = seekers( pClam );
    if( full.size() != 4 )
      return false;
    advance( 20000 );
    advance( 24000 );
    auto pNeighbor = instance.getActiveBNpcByLayoutId( 3637472 );
    if( seekers( pClam ) != full || seekers( pNeighbor ).size() != 4 )
      return false;

    // Three vacancies require two openings. The last vacancy must only produce one add.
    auto pSurvivor = *full.begin();
    for( const auto& pSeeker : full )
      if( pSeeker != pSurvivor )
        pSeeker->takeDamage( pSeeker->getHp(), false );
    advance( 31000 );
    if( seekers( pClam ).size() != 1 )
      return false;
    advance( 35000 );
    if( seekers( pClam ).size() != 3 || seekers( pNeighbor ).size() != 4 )
      return false;
    advance( 42000 );
    advance( 46000 );
    const auto refilled = seekers( pClam );
    if( refilled.size() != 4 || !refilled.count( pSurvivor ) )
      return false;

    pSurvivor->takeDamage( pSurvivor->getHp(), false );
    pClam->takeDamage( pClam->getHp(), false );
    advance( 46001 );
    if( pClam->isAlive() || pShell->getAnimation() != closed )
      return false;
    advance( 53000 );
    advance( 57000 );
    advance( 68000 );
    if( pShell->getAnimation() != closed || seekers( pClam ).size() != 3 )
      return false;

    if( instance.getEObjByName( "Captainsquarterskey" ) || instance.getEObjByName( "WaveriderGatekey" ) )
      return false;
    for( const auto& name : { "KeytotheHole", "Exit" } )
      if( !instance.getEObjByName( name )->getPermissionInvisibility() )
        return false;

    Logger::info( "Sastasha clam vulnerability, two seekers per opening, four per clam, partial refills, death and hidden keys passed" );
    return true;
  }

  static bool openRouteTreasure( Dungeon& dungeon, Entity::Player& player, const nlohmann::json& route, uint64_t now )
  {
    using namespace Network::Packets;
    const auto coffers = dungeon.getCoffers( player );
    if( coffers.size() != route.at( "treasure" ).size() || !dungeon.getLootRights( player ).empty() ||
        dungeon.openTreasure( player, 0 ) )
      return false;

    Network::GameConnection connection( std::make_shared< Network::Hive >(), nullptr );
    size_t pending = 0;
    for( size_t i = 0; i < coffers.size(); ++i )
    {
      dungeon.updateLoot( now + i * 5000 );
      const auto& coffer = coffers[ i ];
      if( !coffer.TreasureId || !coffer.BaseId || coffer.LayoutId != route.at( "treasure" )[ i ].at( "layoutId" ) ||
          coffer.Index != i || coffer.Opened || coffer.ItemCount || coffer.TotalTime ||
          coffer.TimeLeft < 0 || coffer.TimeLeft > 300 || coffer.TimeLimit != 300 ||
          coffer.Level != 1 || coffer.Unknown2 != 1 || coffer.FadeOnOpen != 2 )
        return false;

      // Decode the coordinates as the client does, then interact through the zone handler.
      auto decode = []( uint16_t value ) { return value * ( 2000.f / 65535.f ) - 1000.f; };
      Common::Vector3 pos{ decode( coffer.Pos[ 0 ] ), decode( coffer.Pos[ 1 ] ), decode( coffer.Pos[ 2 ] ) };
      player.setPos( { pos.x + 30.f, pos.y, pos.z }, false );
      if( dungeon.openTreasure( player, coffer.TreasureId ) )
        return false;
      player.setPos( pos, false );

      FFXIVARR_PACKET_RAW request{};
      const auto header = sizeof( FFXIVARR_IPC_HEADER );
      request.data.resize( header + 4 );
      request.data[ 2 ] = 0xB4;
      request.data[ 3 ] = 1;
      std::memcpy( request.data.data() + header, &coffer.TreasureId, sizeof( coffer.TreasureId ) );
      connection.treasureCheckCommand( request, player );
      if( dungeon.getLootRights( player ).size() != pending )
        return false;
      request.data.resize( header + 8 );
      connection.treasureCheckCommand( request, player );
      connection.treasureCheckCommand( request, player );
      const auto rights = dungeon.getLootRights( player );
      const auto opened = dungeon.getCoffers( player );
      const auto count = coffer.LayoutId >= 5787395 && coffer.LayoutId <= 5787397 ? 2u : 1u;
      if( rights.size() != pending + count || rights.back().TreasureId != coffer.TreasureId ||
          opened.size() != coffers.size() || !opened[ i ].Opened || opened[ i ].ItemCount != count ||
          rights.back().TimeLeft != 300.f ||
          rights.front().TimeLeft != 300.f - i * 5.f )
        return false;
      auto list = makeLootItems( player.getId(), opened[ i ] );
      const auto bytes = list->getContent();
      if( bytes.size() != header + 88 || bytes[ 2 ] != 0xBE || bytes[ 3 ] != 1 || bytes[ header + 4 ] != count ||
          list->data().TreasureId != coffer.TreasureId || list->data().TimeLeft != 300.f )
        return false;
      for( uint32_t slot = 0; slot < count; ++slot )
        if( rights[ pending + slot ].Slot != slot || list->data().Items[ slot ] != rights[ pending + slot ].ItemId ||
            ( slot && list->data().Items[ slot ] == list->data().Items[ 0 ] ) )
          return false;
      pending += count;
    }
    return true;
  }

  static Entity::PlayerPtr makeCombatTarget( const Entity::BNpcPtr& pEnemy )
  {
    auto pTarget = Entity::make_Player();
    pTarget->setId( 0x10000002 );
    pTarget->initInventory();
    pTarget->setLookAt( Common::CharaLook::Race, 1 );
    pTarget->setLookAt( Common::CharaLook::Tribe, 1 );
    pTarget->setClassJob( Common::ClassJob::Lancer );
    pTarget->setLevel( 15 );
    pTarget->setTerritoryId( pEnemy->getTerritoryId() );
    pTarget->setTerritoryTypeId( pEnemy->getTerritoryTypeId() );
    equipAdventurer( *pTarget, { 1821 } );
    pTarget->setBoundEncounterId( pEnemy->getBoundEncounterId() );
    pTarget->setLoadingComplete( true );
    return pTarget;
  }

  static void resolveActionResults( uint32_t actionId = 0 )
  {
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    const auto now = Common::Util::getTimeMs();
    tasks.update( now );
    tasks.update( now + Action::integrityDelayMs( true, actionId ) );
  }

  static bool testShalloweye( InstanceContent& instance )
  {
    auto pReaver = instance.createBNpcFromLayoutId( 3981860, 905, Common::BNpcType::Enemy );
    if( !pReaver || pReaver->getAutoAttackId() != 873 || pReaver->getCombatRange() != 20.f )
      return false;

    auto pTarget = makeCombatTarget( pReaver );
    auto nav = instance.getNaviProvider();
    // Clear north/south lane between the cabins. The old +X shot crossed a wall.
    const auto from = nav->findNearestPosition( -80.f, 14.f, 124.f );
    const auto pos = nav->findNearestPosition( -80.f, 14.f, 104.1f );
    if( Common::Util::distance( from, pos ) < 19.f || !nav->visible( from, pos ) )
    {
      Logger::error( "Shalloweye lane obstructed at {} {} {} to {} {} {}, nav ray {}",
                     from.x, from.y, from.z, pos.x, pos.y, pos.z, nav->hasLineOfSight( from, pos ) );
      return false;
    }
    pReaver->setPos( from, false );
    pTarget->setPos( pos, false );
    pReaver->addInRangeActor( pTarget );
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    dtObstacleRef cover{};
    const auto mid = ( from + pos ) / 2.f;
    if( !nav->toggleBox( cover, mid, { 1, 4, 1 }, 0.f, true, Common::Navi::Surface::SightOnly ) ||
        actions.handleTargetedAction( *pReaver, pReaver->getAutoAttackId(), pTarget->getId(), 0 ) ||
        !nav->toggleBox( cover, mid, { 1, 4, 1 }, 0.f, false ) )
      return false;
    if( !actions.handleTargetedAction( *pReaver, 101, pReaver->getId(), 0 ) )
      return false;
    resolveActionResults();
    if( !pReaver->hasStatusEffect( 125 ) )
    {
      Logger::error( "Reaver did not gain Raging Strikes" );
      return false;
    }

    for( uint32_t id : { pReaver->getAutoAttackId(), 97u } )
    {
      const auto hp = pTarget->getHp();
      if( !actions.handleTargetedAction( *pReaver, id, pTarget->getId(), 0 ) )
      {
        Logger::error( "Reaver could not use action {} with {} TP, target HP {}/{}, alive {}, valid target {}", id,
                       pReaver->getTp(), hp, pTarget->getMaxHp(), pTarget->isAlive(), pReaver->canResolveAction( *pTarget ) );
        return false;
      }
      resolveActionResults( id );
      if( pTarget->getHp() >= hp )
      {
        Logger::error( "Reaver action {} did no damage, target HP {}, hostile {}", id, hp, pReaver->isHostile( *pTarget ) );
        return false;
      }
    }
    pReaver->removeInRangeActor( *pTarget );
    instance.removeActor( pReaver );
    Logger::info( "Shalloweye ranged attack, Raging Strikes and Heavy Shot passed" );
    return true;
  }

  static bool testChargedWhisker( const Entity::BNpcPtr& pChopper )
  {
    auto pTarget = makeCombatTarget( pChopper );
    const auto hp = pTarget->getHp();
    pChopper->addInRangeActor( pTarget );
    auto pos = pChopper->getPos();
    pos.x += pChopper->getRadius() + 4.f;
    pTarget->setPos( pos, false );

    Action::Action whisker( pChopper, 351, 0 );
    whisker.setTargetId( pChopper->getId() );
    whisker.setPos( pChopper->getPos() );
    std::vector< Entity::CharaPtr > hits;
    if( !whisker.init() || !whisker.isAreaAttack() || whisker.getCastTime() != 3000 ||
        whisker.coversPosition( pos ) || whisker.snapshotAffectedActors( hits ) )
      return false;

    pos.x -= 2.f;
    pTarget->setPos( pos, false );
    whisker.buildActionResults();
    resolveActionResults();
    pChopper->removeInRangeActor( *pTarget );
    if( !whisker.coversPosition( pos ) || whisker.getHitChara() != pTarget ||
        !pTarget->hasStatusEffect( 17 ) || pTarget->getHp() != hp )
    {
      Logger::error( "Charged Whisker coverage {}, hit {}, paralysis {}, HP {} of {}", whisker.coversPosition( pos ),
                     whisker.getHitChara() == pTarget, pTarget->hasStatusEffect( 17 ), pTarget->getHp(), hp );
      return false;
    }
    return true;
  }

  static bool testSastashaHit( const Entity::BNpcPtr& enemy, Action::Action& action,
                               const Encounter::EncounterAction* rule = nullptr )
  {
    auto target = makeCombatTarget( enemy );
    auto pos = enemy->getPos();
    pos.x += 2.f;
    target->setPos( pos, false );
    enemy->addInRangeActor( target );
    if( rule )
    {
      enemy->face( pos );
      action.setPos( enemy->getPos() );
      action.setRot( enemy->getRot() );
      action.setTargetId( rule->targetSelf ? enemy->getId() : target->getId() );
      if( !action.init( rule->fallbackPotency ) )
        return false;
    }
    const auto hp = target->getHp();
    action.buildActionResults();
    resolveActionResults( action.getId() );
    enemy->removeInRangeActor( *target );
    if( action.isInterrupted() || target->getHp() >= hp )
    {
      Logger::error( "Sastasha action {} did no damage, interrupted={}, hits={}, in area={}",
                     action.getId(), action.isInterrupted(), action.getHitCharas().size(), action.coversPosition( pos ) );
      return false;
    }
    Logger::info( "Sastasha action {} hit for {} HP", action.getId(), hp - target->getHp() );
    return true;
  }

  static bool testSastashaRule( const Entity::BNpcPtr& enemy, const char* path, uint32_t id )
  {
    auto def = Encounter::EncounterDefinition::load( path );
    const auto& rule = def.actions.at( enemy->getBNpcNameId() ).front();
    Action::Action action( enemy, id, 0 );
    return rule.rotation.front() == id && testSastashaHit( enemy, action, &rule );
  }

  static bool testSastashaProgression( InstanceContent& instance )
  {
    using namespace Sapphire::World::Encounter;
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto pPlayer = Entity::make_Player();
    pPlayer->setId( 0x10000001 );
    pPlayer->setTerritoryId( instance.getGuId() );
    pPlayer->setTerritoryTypeId( instance.getTerritoryTypeId() );
    pPlayer->setHp( 100 );
    pPlayer->initInventory();
    if( !instance.bindPlayer( pPlayer->getId() ) )
      return false;
    // The entrance pair (100) and the mixed pack (102) use the links sent in NpcSpawn.
    instance.updateSpawnPoints();
    for( const auto& [ layout, hp ] : std::map< uint32_t, uint32_t >{
           { 3725388, 1068 }, { 3725390, 1068 }, { 3725392, 1068 }, { 3725423, 1068 },
           { 3725425, 1068 }, { 3725818, 1068 }, { 3726787, 1068 }, { 3978786, 1172 },
           { 3978792, 1068 }, { 4106638, 1068 }, { 3982023, 905 }, { 3982024, 905 }, { 4125433, 905 }, { 4125434, 319 },
           { 3725935, 905 }, { 3796116, 905 }, { 3981862, 994 }, { 3981889, 905 }, { 3981860, 905 },
           { 4191890, 24 }, { 4191892, 24 }, { 4191893, 24 }, { 4191894, 24 }, { 4191895, 24 }, { 4191896, 24 }, { 4191897, 24 } } )
    {
      auto enemy = instance.getActiveBNpcByLayoutId( layout );
      if( !enemy )
        return false;
      NpcSpawnPacket spawn( *enemy, *pPlayer );
      if( spawn.data().Hp != hp || spawn.data().HpMax != hp || spawn.data().ActiveType != 3 )
        return false;
    }
    if( !testSastashaRule( instance.getActiveBNpcByLayoutId( 3981889 ), "dungeons/sastasha/Reef", 865 ) )
      return false;
    auto pair = instance.getActiveBNpcByLayoutId( 3725388 );
    auto mate = instance.getActiveBNpcByLayoutId( 3725390 );
    auto nearby = instance.getActiveBNpcByLayoutId( 3725392 );
    auto pack = instance.getActiveBNpcByLayoutId( 3725818 );
    auto first = instance.getActiveBNpcByLayoutId( 3725423 );
    auto second = instance.getActiveBNpcByLayoutId( 3725425 );
    if( !pair || !mate || !nearby || !pack || !first || !second )
      return false;
    static_assert( questBattleBaseExp( 234, 142, 298 ) == 83 && questBattleBaseExp( 235, 1930, 1709 ) == 110 );
    static_assert( questBattleBaseExp( 289, 115, 1659 ) == 8 && questBattleBaseExp( 291, 1919, 1683 ) == 118 );
    static_assert( questBattleBaseExp( 319, 56, 1679 ) == 156 && questBattleBaseExp( 320, 1927, 1701 ) == 300 );
    static_assert( !questBattleBaseExp( 148, 142, 298 ) && !questBattleBaseExp( 234, 56, 1679 ) );
    if( withMonsterBonus( questBattleBaseExp( 285, 1950, 2047 ), 120 ) != 198 ||
        withMonsterBonus( questBattleBaseExp( 285, 1949, 2046 ), 120 ) != 209 )
      return false;
    if( monsterBaseExp( *pair ) != 308 )
      return false;
    pPlayer->setPos( pair->getPos(), false );
    pair->aggro( pPlayer );
    if( !mate->hateListHasActor( pPlayer ) || mate->getTargetId() != pPlayer->getId() ||
        nearby->hateListHasActor( pPlayer ) || pack->hateListHasActor( pPlayer ) )
      return false;
    pPlayer->setPos( pack->getPos(), false );
    pack->onActionHostile( pPlayer, 10 );
    if( !first->hateListHasActor( pPlayer ) || !second->hateListHasActor( pPlayer ) || nearby->hateListHasActor( pPlayer ) )
      return false;
    for( const auto& enemy : { pair, mate, pack, first, second } )
      enemy->hateListClear();
    Logger::info( "Sastasha linked pairs and mixed packs assist on sight and direct attacks without pulling adjacent groups" );
    const auto director = instance.getDirectorId();
    const auto start = Common::Util::getTimeMs();
    auto advance = [ & ]( uint64_t elapsed ) { scripts.onInstanceUpdate( instance, start + elapsed ); };
    auto touch = [ & ]( const char* name, bool scene = false ) {
      auto pObject = instance.getEObjByName( name );
      pPlayer->setPos( pObject->getPos(), false );
      events.eventStart( *pPlayer, pObject->getId(), director, Event::EventHandler::Talk, 0, 0 );
      instance.onTalk( *pPlayer, director, pObject->getId() );
      if( scene )
        events.handleReturnEventScene( *pPlayer, director, 1, 0, 1, { 0 } );
      if( auto pAction = pPlayer->getCurrentAction() )
      {
        pAction->execute();
        pPlayer->setCurrentAction( nullptr );
      }
      events.checkEvent( *pPlayer, director );
    };

    auto pSwitch = instance.getEObjByName( "Inconspicuousswitch" );
    const char* correct = nullptr;
    for( const auto name : { "Bluecoralformation", "Redcoralformation", "Greencoralformation" } )
    {
      if( instance.getEObjByName( name )->getBaseId() == instance.getCustomVar( 0 ) )
        correct = name;
      else
        touch( name, true );
    }
    if( !correct || !pSwitch->getPermissionInvisibility() || !instance.getActiveBNpcByLayoutId( 4217967 ) ||
        !instance.getActiveBNpcByLayoutId( 4217968 ) )
      return false;
    touch( correct, true );
    touch( "Inconspicuousswitch" );
    auto pChopper = instance.getActiveBNpcByLayoutId( 4035011 );
    auto pHiddenDoor = instance.getEObjByName( "Hiddendoor" );
    if( !pChopper || !pHiddenDoor || !pHiddenDoor->isCollisionEnabled() || pHiddenDoor->getState() != 3 )
      return false;
    if( monsterBaseExp( *pChopper ) != 1111 || withMonsterBonus( 1111, 120 ) != 2444 ||
        withMonsterBonus( 3333, 0 ) != 3333 || withMonsterBonus( UINT32_MAX, 50 ) != UINT32_MAX )
      return false;
    if( pChopper->getMaxHp() != 3828 || pChopper->getAutoAttackId() != 870 || !testChargedWhisker( pChopper ) )
    {
      Logger::error( "Chopper attack profile or Charged Whisker failed" );
      return false;
    }
    // Each Whisker must wait for its own threshold, even on a fast pull.
    pPlayer->setPos( pChopper->getPos(), false );
    pChopper->aggro( pPlayer );
    advance( 5 );
    unsigned tick = 10;
    for( auto percent : { 67, 40, 18 } )
    {
      const auto boundary = ( pChopper->getMaxHp() * percent + 99 ) / 100;
      pChopper->setHp( boundary );
      advance( tick++ );
      if( pChopper->getCurrentAction() )
        return false;
      pChopper->setHp( boundary - 1 );
      advance( tick++ );
      auto cast = pChopper->getCurrentAction();
      if( !cast || cast->getId() != 351 || cast->getCastTime() != 3000 )
      {
        Logger::error( "Missing Charged Whisker below {}%", percent );
        return false;
      }
      pChopper->setCurrentAction( nullptr );
    }
    Logger::info( "Chopper HP thresholds and Charged Whisker casts passed" );
    pChopper->setHp( 0 );
    advance( 100 );
    touch( "Inconspicuousswitch" );
    if( pHiddenDoor->isCollisionEnabled() || pHiddenDoor->getState() != 2 || !pSwitch->getPermissionInvisibility() )
      return false;
    Logger::info( "Sastasha coral traps, Chopper, switch, door state and collision passed" );

    if( !testShalloweye( instance ) )
    {
      Logger::error( "Shalloweye combat failed" );
      return false;
    }

    auto runsAway = [&]( const Entity::BNpcPtr& captain ) {
      auto navi = instance.getNaviProvider();
      if( !navi || captain->getState() != Entity::BNpcState::Retreat )
        return false;
      const auto from = captain->getPos();
      for( uint64_t step = 1; step <= 40; ++step )
      {
        captain->update( start + 600 + step * 100 );
        navi->update( 0.1f );
      }
      const auto to = captain->getPos();
      Logger::info( "Madison {} retreated from ({}, {}) to ({}, {})", captain->getLayoutId(), from.x, from.z, to.x, to.z );
      return to.x < from.x - 4.f && Common::Util::distance( from, to ) > 8.f &&
             captain->hasFlag( Entity::Untargetable ) && captain->getHateList().empty();
    };
    auto dropsKey = [&]( const Entity::BNpcPtr& guard, const char* name ) {
      auto deathPos = guard->getPos();
      deathPos.x += 3.f;
      deathPos.z -= 5.f;
      guard->setPos( deathPos, false );
      guard->takeDamage( guard->getHp(), false );
      auto key = instance.getEObjByName( name );
      return key && !key->getPermissionInvisibility() && Common::Util::distance( key->getPos(), deathPos ) < 0.01f;
    };
    auto pFirst = instance.getActiveBNpcByLayoutId( 3988325 );
    for( auto layout : { 3981887u, 3981888u } )
    {
      auto guard = instance.getActiveBNpcByLayoutId( layout );
      if( !guard || guard->getMaxHp() != 1068 )
        return false;
    }
    if( !pFirst || pFirst->getMaxHp() != 4785 )
      return false;
    pPlayer->setClassJob( Common::ClassJob::Lancer );
    pPlayer->setLevel( 15 );
    pPlayer->setCurrentExp( 0 );
    pPlayer->expChain() = {};
    const auto captainExp = OfflineRules::scale( 1111, OfflineRules::get().monsterExp );
    pFirst->aggro( pPlayer );
    pFirst->takeDamage( pFirst->getHp(), false );
    advance( 200 );
    if( pPlayer->getCurrentExp() != captainExp )
      return false;
    auto pGuard = instance.getActiveBNpcByLayoutId( 3981878 );
    if( !pFirst->isAlive() || !pFirst->hasFlag( Entity::Untargetable ) || !pGuard ||
        instance.getEObjByName( "Rambadedoor" )->isCollisionEnabled() || !runsAway( pFirst ) )
      return false;

    touch( "KeytotheHole" );
    touch( "TheHole", true );
    if( instance.getEObjByName( "TheHole" )->isCollisionEnabled() || !instance.getActiveBNpcByLayoutId( 4138739 ) ||
        !instance.getActiveBNpcByLayoutId( 4142096 ) )
      return false;

    touch( "Captainsquarters" );
    if( !instance.getEObjByName( "Captainsquarters" )->isCollisionEnabled() )
      return false;
    if( !dropsKey( pGuard, "Captainsquarterskey" ) )
      return false;
    touch( "Captainsquarterskey" );
    touch( "Captainsquarters", true );
    auto pReaver = instance.getActiveBNpcByLayoutId( 3282344 );
    if( !pReaver || instance.getEObjByName( "Captainsquarters" )->isCollisionEnabled() )
      return false;
    pPlayer->setPos( pReaver->getPos() + Common::Vector3{ 2.f, 0.f, 0.f }, false );
    pReaver->aggro( pPlayer );
    pReaver->setHp( 905 );
    advance( 250 );
    auto overpower = pReaver->getCurrentAction();
    if( !overpower || overpower->getId() != 1005 || overpower->getCastTime() != 4000 ||
        !testSastashaHit( pReaver, *overpower ) )
      return false;
    pReaver->setCurrentAction( nullptr );
    if( !dropsKey( pReaver, "WaveriderGatekey" ) )
      return false;
    touch( "WaveriderGatekey" );
    touch( "WaveriderGate", true );
    if( instance.getEObjByName( "WaveriderGate" )->isCollisionEnabled() )
      return false;
    Logger::info( "Madison retreat, key drops and Waverider Gate passed" );

    auto pSecond = instance.getEncounter( "Madison2" );
    auto pGate = instance.getEObjByName( "sgbg_s1d1_m1_pri1" );
    auto pCaptain = pSecond->getBNpc( 4035056 );
    if( !pCaptain || pCaptain->getMaxHp() != 4785 || !pSecond->getBNpc( 3978797 ) || !pSecond->getBNpc( 3988324 ) ||
        !pGate->isCollisionEnabled() || pSecond->getBNpc( 3988322 ) )
      return false;
    pPlayer->setPos( pCaptain->getPos(), false );
    pSecond->getBNpc( 3978797 )->aggro( pPlayer );
    advance( 300 );
    pCaptain->setHp( pCaptain->getMaxHp() / 2 );
    advance( 400 );
    advance( 500 );
    for( auto layout : { 3988322, 3988323, 4087814, 4087815 } )
    {
      auto pDog = pSecond->getBNpc( layout );
      if( !pDog || pDog->getMaxHp() != 269 || !pDog->hateListHasActor( pPlayer ) || pGate->isCollisionEnabled() )
      {
        Logger::error( "Madison hound {} missing or idle, gate closed {}", layout, pGate->isCollisionEnabled() );
        return false;
      }
    }
    pSecond->reset();
    if( !pGate->isCollisionEnabled() || pSecond->getBNpc( 3988322 ) || pPlayer->getCurrentExp() != captainExp )
      return false;
    pPlayer->expChain() = {};
    pCaptain = pSecond->getBNpc( 4035056 );
    pCaptain->aggro( pPlayer );
    advance( 525 );
    pCaptain->setHp( pCaptain->getMaxHp() / 2 );
    advance( 550 );
    pCaptain->setHp( 957 ); // Exactly 20% of 4785.
    advance( 575 );
    if( pCaptain->hasFlag( Entity::Untargetable ) || pSecond->getStatus() != EncounterStatus::ACTIVE )
      return false;
    pCaptain->takeDamage( 1, false );
    advance( 600 );
    if( !pCaptain->isAlive() || !pCaptain->hasFlag( Entity::Untargetable ) || pSecond->getStatus() != EncounterStatus::SUCCESS ||
        !runsAway( pCaptain ) )
      return false;
    // Let the old fixed timeout expire with each captain still moving.
    advance( 700 );
    advance( 800 );
    advance( 3000 );
    advance( 9000 );
    if( pPlayer->getCurrentExp() != 2 * captainExp )
      return false;
    Logger::info( "Both Madison retreats paid once, with no XP for a reset" );
    for( const auto& captain : { pFirst, pCaptain } )
    {
      const auto firstFight = captain == pFirst;
      auto fight = instance.getEncounter( firstFight ? "Madison" : "Madison2" );
      auto bird = fight->getBNpc( firstFight ? 4192074 : 4192083 );
      if( !bird || bird->getBNpcNameId() != 108 || !bird->hasFlag( Entity::Untargetable ) ||
          NpcSpawnPacket( *bird, *pPlayer ).data().ActiveType != 1 ||
          !fight->getTimelinePack()->isPhaseActive( "Madison Pet", "Run Away" ) ||
          Common::Util::distance( bird->getPos(), bird->getSpawnPos() ) < 8.f ||
          Common::Util::distance( bird->getPos(), captain->getPos() ) > 5.f )
      {
        Logger::error( "Madison {} lost his parrot during retreat", captain->getLayoutId() );
        return false;
      }
      auto& route = captain->getController()->getPath();
      const uint32_t expectedPath = firstFight ? 4092910 : 4092927;
      if( route.m_serverPathId != expectedPath || route.m_points.empty() ||
          route.m_points.size() != instance.getServerPathPoints( expectedPath ).size() )
        return false;
      const auto end = route.m_points.back();
      if( route.m_active && !instance.getActiveBNpcByLayoutId( captain->getLayoutId() ) )
        return false;
      for( uint64_t step = 1; route.m_active && step <= 500; ++step )
      {
        captain->update( start + 9000 + step * 100 );
        instance.getNaviProvider()->update( 0.1f );
      }
      const auto distance = Common::Util::distance( captain->getPos(), end );
      Logger::info( "Madison {} ended {} from final waypoint, active={}", captain->getLayoutId(), distance, route.m_active );
      if( route.m_active || distance > 3.f )
        return false;
    }
    advance( 9050 );
    if( instance.getActiveBNpcByLayoutId( 3988325 ) || instance.getActiveBNpcByLayoutId( 4035056 ) ||
        instance.getActiveBNpcByLayoutId( 4192074 ) || instance.getActiveBNpcByLayoutId( 4192083 ) )
      return false;
    for( auto layout : { 3988322, 3988323, 4087814, 4087815 } )
    {
      auto pDog = instance.getActiveBNpcByLayoutId( layout );
      if( !pDog || !pDog->hateListHasActor( pPlayer ) || pDog->getBoundEncounterId() || pSecond->getBNpc( layout ) )
      {
        Logger::error( "Hound {} did not continue fighting after retreat", layout );
        return false;
      }
    }
    Logger::info( "Madison crew, four hounds, enmity, reset and retreat passed" );

    auto pDenn = instance.getEncounter( "Denn" );
    if( pDenn->getStatus() != EncounterStatus::UNINITIALIZED || instance.getActiveBNpcByLayoutId( 3978771 ) ||
        !instance.getActiveBNpcByLayoutId( 4334189 ) || !instance.getActiveBNpcByLayoutId( 4334190 ) )
      return false;
    auto trigger = Common::Service< InstanceObjectCache >::ref().getGimmickRect( 157, 4069552 );
    if( !trigger )
      return false;
    scripts.onEnterEventRange( instance, *pPlayer, *trigger );
    advance( 9075 );
    if( instance.getActiveBNpcByLayoutId( 3978771 ) )
      return false;
    events.handleReturnEventScene( *pPlayer, director, 3, 0, 1, { 0 } );
    events.checkEvent( *pPlayer, director );
    auto pBoss = pDenn->getBNpc( 3978771 );
    if( !pBoss || pBoss->getMaxHp() != 5869 || pBoss->getAutoAttackId() != 871 || monsterBaseExp( *pBoss ) != 3333 )
      return false;
    // Denn uses demihuman skeleton 1007 (sheet row 11007). Move the target
    // during the chase to exercise both run speed and route refresh.
    const auto origin = pBoss->getPos();
    pPlayer->setPos( origin.x + 17.f, origin.y, origin.z, false );
    pBoss->aggro( pPlayer );
    for( uint64_t step = 0; step < 15; ++step )
    {
      if( step == 6 )
        pPlayer->setPos( origin.x + 16.f, origin.y, origin.z + 4.f, false );
      pBoss->update( start + 9000 + step * 100 );
      instance.getNaviProvider()->update( 0.1f );
    }
    const auto traveled = Common::Util::distance( origin, pBoss->getPos() );
    Logger::info( "Denn chase speed {}, moved {} in 1.4 seconds", pBoss->getCurrentSpeed(), traveled );
    if( pBoss->getCurrentSpeed() != 5.f || traveled < 4.f ||
        Common::Util::distance( pBoss->getNaviMoveTarget(), pPlayer->getPos() ) > 0.1f )
      return false;
    Logger::info( "Sastasha monster, shade seeker, Chopper and Denn experience passed" );
    Action::Action cone( pBoss, 556, 0 );
    cone.setTargetId( pBoss->getId() );
    cone.setPos( pBoss->getPos() );
    if( !cone.init() || !cone.isAreaAttack() || cone.getCastTime() != 3500 ||
        cone.getDisplayedCastTime() != 3200 || pBoss->getAutoAttackId() != 871 )
    {
      Logger::error( "Denn 556 area={}, cast={} ms, auto-attack={}", cone.isAreaAttack(), cone.getCastTime(), pBoss->getAutoAttackId() );
      return false;
    }
    auto pTimeline = pDenn->getTimelinePack();
    if( !pBoss || !pTimeline || instance.getActiveBNpcByLayoutId( 4334189 ) || instance.getActiveBNpcByLayoutId( 4334190 ) )
      return false;
    Logger::info( "Both Madison parrots followed and Denn spawned after scene 3 returned" );
    // Idle must only replace the two active animation bits, preserving independent flags.
    auto pGrate = instance.getEObjByName( "Unnaturalripples" );
    pGrate->setAnimation( 0x10 );
    pTimeline->requestPhaseTransition( "Unnaturalripples", "Setup Phase" );
    if( pGrate->getAnimation() != 0x10 )
      return false;
    pGrate->setAnimation( 0x15 );
    pTimeline->requestPhaseTransition( "Unnaturalripples", "Setup Phase" );
    if( pGrate->getAnimation() != 0x1A )
      return false;
    pTimeline->requestPhaseTransition( "Unnaturalripples", "Setup Phase" );
    if( pGrate->getAnimation() != 0x1A )
      return false;
    pPlayer->setPos( pBoss->getPos(), false );
    pBoss->setHp( pBoss->getMaxHp() * 8 / 10 );
    advance( 9100 );
    advance( 9200 );
    if( instance.getActiveBNpcByLayoutId( 4334189 ) || instance.getActiveBNpcByLayoutId( 4334190 ) )
      return false;
    if( !pTimeline->isPhaseActive( "Unnaturalripples_2", "Bubbles" ) ||
        !pTimeline->isPhaseActive( "Unnaturalripples", "Bubbles" ) ||
        pTimeline->isPhaseActive( "Unnaturalripples_1", "Bubbles" ) )
      return false;
    touch( "Unnaturalripples_2" );
    if( !pTimeline->isPhaseActive( "Unnaturalripples_2", "Bubbles Interrupt" ) )
      return false;
    pBoss->setHp( pBoss->getMaxHp() * 6 / 10 );
    advance( 19100 );
    pBoss->setHp( pBoss->getMaxHp() * 4 / 10 );
    advance( 28100 );
    advance( 44099 );
    if( !pTimeline->isPhaseActive( "Unnaturalripples_3", "Bubbles" ) || pDenn->getBNpc( 3978761 ) )
      return false;
    advance( 44100 );
    if( pDenn->getBNpc( 4064937 ) || !pDenn->getBNpc( 4064938 ) || !pDenn->getBNpc( 3978761 ) || !pDenn->getBNpc( 3978770 ) )
    {
      Logger::error( "Denn guard spawn or interruption failed" );
      return false;
    }
    Logger::info( "Denn guard and interrupt passed" );
    pDenn->reset();
    if( pDenn->getBNpc( 4064938 ) || instance.getEObjByName( "Unnaturalripples_3" )->getAnimation() != 10 )
      return false;
    // A slow pull releases the first two grates even if the later HP thresholds never fire.
    pTimeline = pDenn->getTimelinePack();
    pBoss = pDenn->getBNpc( 3978771 );
    // Stand in melee range of the fresh boss so True Thrust can resolve.
    pPlayer->setPos( origin.x + 2.f, origin.y, origin.z, false );
    pBoss->aggro( pPlayer );
    pBoss->setTargetId( pPlayer->getId() );
    pBoss->face( pPlayer->getPos() );
    pBoss->setHp( pBoss->getMaxHp() * 8 / 10 );
    advance( 45000 );
    advance( 45100 );
    advance( 52100 );
    advance( 60100 );
    advance( 61099 );
    if( pDenn->getBNpc( 3978761 ) || pDenn->getBNpc( 4064937 ) )
      return false;
    advance( 61100 );
    for( auto layout : { 3978761, 4064937 } )
    {
      auto pGuard = pDenn->getBNpc( layout );
      if( !pGuard || pGuard->getMaxHp() != 315 || !pGuard->hateListHasActor( pPlayer ) )
        return false;
    }
    if( pDenn->getBNpc( 3978770 ) || pDenn->getBNpc( 4064938 ) )
      return false;
    // A later wave reopens the two spent grates and adds a third. A
    // surviving guard keeps its identity, a defeated one must be replaced.
    auto survivor = pDenn->getBNpc( 3978761 );
    auto defeated = pDenn->getBNpc( 4064937 );
    if( !testSastashaRule( survivor, "dungeons/sastasha/Denn", 555 ) )
      return false;
    defeated->setHp( 0 );
    advance( 61200 );
    advance( 63300 );
    pBoss->setHp( pBoss->getMaxHp() * 6 / 10 );
    advance( 64000 );
    if( !pTimeline->isPhaseActive( "Unnaturalripples", "Bubbles" ) ||
        !pTimeline->isPhaseActive( "Unnaturalripples_2", "Bubbles" ) )
      return false;
    // The attack loop started at 45100 and keeps time across ripple waves.
    advance( 64599 );
    if( pBoss->getCurrentAction() )
      return false;
    advance( 64600 );
    auto hydroball = pBoss->getCurrentAction();
    if( !hydroball || hydroball->getId() != 556 || hydroball->getCastTime() != 3500 )
      return false;
    pBoss->setCurrentAction( nullptr );
    advance( 80000 );
    auto replacement = pDenn->getBNpc( 4064937 );
    if( pDenn->getBNpc( 3978761 ) != survivor || !replacement || replacement == defeated ||
        !replacement->isAlive() || !pDenn->getBNpc( 3978770 ) || pDenn->getBNpc( 4064938 ) )
      return false;
    Logger::info( "Denn Hydroball, 16-second release, repeated grates and guard enmity passed" );
    pDenn->reset();
    pDenn->getBNpc( 3978771 )->setHp( 0 );
    Logger::info( "Denn reset passed" );
    advance( 90200 );
    if( instance.getState() != InstanceContentState::DutyFinished || instance.getEObjByName( "Exit" )->getPermissionInvisibility() )
      return false;
    auto& dungeon = instance.getDungeon();
    dungeon.update( start + 91000 );
    std::ifstream input( "data/encounterTimelines/dungeons/sastasha/route.json" );
    if( !openRouteTreasure( dungeon, *pPlayer, nlohmann::json::parse( input ), start + 92000 ) )
      return false;
    instance.unbindPlayer( pPlayer->getId() );
    dungeon.updateLoot( start + 410000 );
    if( pPlayer->getFreeSlotsInBags() != 100 )
      return false;
    Logger::info( "Denn bubbles, interruption, guard spawn, reset and duty completion passed" );
    return true;
  }

  static bool hasDeepcroftAction( const Encounter::EncounterDefinition& def, uint32_t nameId, uint32_t action,
                                 uint32_t delay, uint32_t cooldown, uint32_t hpMax = 100 )
  {
    const auto& rules = def.actions.at( nameId );
    return std::any_of( rules.begin(), rules.end(), [ & ]( const auto& rule ) {
      return rule.rotation.size() == 1 && rule.rotation.front() == action &&
             rule.initialDelayMs == delay && rule.cooldownMs == cooldown && rule.hpMax == hpMax;
    } );
  }

  static bool testGalvanthActions( const Entity::BNpcPtr& boss )
  {
    if( !boss || boss->getAutoAttackId() || boss->getMaxHp() != 6329 || monsterBaseExp( *boss ) != 2319 )
      return false;
    auto target = makeCombatTarget( boss );
    target->setPos( boss->getPos() + Common::Vector3{ 1.f, 0.f, 0.f }, false );
    boss->addInRangeActor( target );
    auto hp = target->getHp();
    Action::Action blast( boss, 987, 0 );
    blast.setTargetId( boss->getId() );
    blast.setPos( boss->getPos() );
    if( !blast.init() || !blast.isAreaAttack() || blast.getCastTime() != 5000 || blast.getDisplayedCastTime() != 4700 )
      return false;
    blast.buildActionResults();
    resolveActionResults();
    if( !target->hasStatusEffect( 17 ) || target->getHp() >= hp )
      return false;

    hp = target->getHp();
    boss->setHp( boss->getMaxHp() / 2 );
    const auto wounded = boss->getHp();
    if( !Common::Service< Manager::ActionMgr >::ref().handleTargetedAction( *boss, 988, target->getId(), 0 ) )
      return false;
    resolveActionResults();
    boss->removeInRangeActor( *target );
    const auto recovered = boss->getHp() - wounded;
    if( !recovered || recovered != ( hp - target->getHp() ) / 4 )
    {
      Logger::error( "Drain Touch healed {} for {} HP lost", recovered, hp - target->getHp() );
      return false;
    }
    return true;
  }

  static bool testExperienceBonuses()
  {
    static_assert( dungeonBossBaseExp( 161, 2790304 ) == 4287 );
    static_assert( !dungeonBossBaseExp( 148, 2790304 ) && !dungeonBossBaseExp( 161, 4023381 ) );
    static_assert( !dungeonBossBaseExp( 441, 5778003 ) && !dungeonBossBaseExp( 158, 3977798 ) );
    static_assert( dungeonBossBaseExp( 166, 3633631 ) + dungeonBossBaseExp( 166, 3633633 ) == 3734 );
    static_assert( dungeonBossBaseExp( 441, 5778002 ) == 83158 );
    auto& data = Common::Service< Data::ExdData >::ref();
    // Field, quest battle, guildhest, trial and zero-total level 60 dungeon.
    for( auto territory : { 148u, 234u, 190u, 202u, 420u } )
      if( dungeonMobExp( data, territory ) )
        return false;
    if( dungeonMobExp( data, 168 ) != 1330 || dungeonMobExp( data, 172 ) != 1584 ||
        dungeonMobExp( data, 159 ) != 1886 || dungeonMobExp( data, 435 ) != 3548 )
      return false;

    ExpChain chain;
    const auto start = chain.credit( 0, 53, 53 );
    if( start.count || start.timer != 10000 || start.bonus || chain.credit( 100, 53, 52 ).timer )
      return false;
    const auto first = chain.credit( 40000, 53, 54 );
    const auto second = chain.credit( 117000, 53, 53 );
    const auto third = chain.credit( 120000, 53, 53 );
    const auto fourth = chain.credit( 125000, 53, 53 );
    const auto fifth = chain.credit( 126000, 53, 53 );
    if( first.count != 1 || first.timer != 8000 || first.bonus != 20 ||
        second.count != 2 || second.timer != 6000 || second.bonus != 25 ||
        third.count != 3 || third.timer != 4000 || third.bonus != 30 ||
        fourth.count != 4 || fourth.timer != 2000 || fourth.bonus != 40 ||
        fifth.count != 5 || fifth.timer != 1000 || fifth.bonus != 50 ||
        chain.credit( 127000, 53, 53 ).bonus != 50 || chain.credit( 137000, 53, 53 ).count ||
        chain.credit( 138000, 53, 53 ).count != 1 || chain.credit( 228000, 53, 53 ).count )
      return false;
    Logger::info( "EXP chain timers, level eligibility, expiration and bonus tiers passed" );

    using Job = Common::ClassJob;
    using Source = Manager::PlayerMgr::ExpSource;
    static_assert( offsetof( FFXIVIpcPlayerStatus, RestPoint ) == 0x14 );
    static_assert( offsetof( FFXIVIpcPlayerStatusUpdate, RestPoint ) == 0x0C );
    auto& cache = Common::Service< InstanceObjectCache >::ref();
    if( !cache.inRestRange( 132, { 85.f, 7.f, 56.f } ) || !cache.inRestRange( 148, { 28.f, 10.f, 47.f } ) ||
        cache.inRestRange( 148, { 150.f, 18.f, -78.f } ) || cache.inRestRange( 157, {} ) )
    {
      Logger::error( "Sanctuary map ranges failed in Gridania, Central Shroud or Sastasha" );
      return false;
    }
    auto& mgr = Common::Service< Manager::PlayerMgr >::ref();
    auto player = Entity::make_Player();
    player->setId( 0x10000004 );
    player->setClassJob( Job::Miner );
    player->setLevel( 60 );
    player->setClassJob( Job::Lancer );
    player->setLevel( 26 );
    auto& rest = player->restedExp();
    rest.restore( 30, 100, 110, false );
    if( rest.seconds != 30 || rest.update( 120, false ) || rest.update( 129, true ) ||
        !rest.update( 130, true ) || rest.seconds != 40 )
      return false;
    rest.restore( 400, 100, 1000000, true );
    if( rest.seconds != 604800 || !rest.update( 1000010, true ) || rest.seconds != 604800 )
      return false;
    rest.restore( 0, 0, 1000000, true );
    if( rest.seconds || mgr.onGainExp( *player, 100, Source::Monster, 123 ) != 100 )
      return false;

    // An equal-level combat class and a higher gatherer do not qualify.
    player->setClassJob( Job::Conjurer );
    player->setLevel( 26 );
    if( mgr.onGainExp( *player, 100, Source::Monster, 123 ) != 100 )
      return false;
    player->setClassJob( Job::Lancer );
    player->setLevel( 55 );
    player->setClassJob( Job::Conjurer );
    player->setLevelSync( 19 );
    rest.restore( 63113, 100, 110, true );
    player->setCurrentExp( 53839 );
    PlayerSetupPacket setup( *player );
    if( setup.data().RestPoint != 63123 )
      return false;
    // Tam-Tara's 3.35 capture spends 1,063 seconds at actual Lv26, synced to 19.
    // The recorded player also had another 20% modifier.
    if( mgr.onGainExp( *player, 386, Source::Monster, 123 ) != 965 || rest.seconds != 62060 ||
        mgr.onGainExp( *player, 100, Source::Fate ) != 200 || rest.seconds != 62060 ||
        mgr.onGainExp( *player, 100 ) != 100 || rest.seconds != 62060 )
    {
      Logger::error( "Unexpected synced EXP award {} or rested time {}", player->getCurrentExp(), rest.seconds );
      return false;
    }
    player->setCurrentExp( 0 );
    player->setLevel( 50 );
    if( mgr.onGainExp( *player, 100, Source::Monster, 123 ) != 200 ||
        mgr.onGainExp( *player, 100, Source::Monster, 123, 20 ) != 230 ||
        mgr.onGainExp( *player, 100, Source::Fate ) != 150 )
      return false;
    player->setLevelSync( 0 );
    player->setLevel( 33 );
    rest.seconds = 180;
    // quest_instanced_battle_full6.xml drops from +170 to +129 to +120.
    if( mgr.onGainExp( *player, 90, Source::Monster, 123 ) != 225 || rest.seconds != 47 ||
        mgr.onGainExp( *player, 156, Source::Monster, 123 ) != 326 || rest.seconds != 0 ||
        mgr.onGainExp( *player, 90, Source::Monster, 123 ) != 180 )
    {
      Logger::error( "Partial rested award failed, EXP {} remainder {}", player->getCurrentExp(), rest.seconds );
      return false;
    }
    // The July 3 capture has a highest-level Black Mage and no Armoury
    // bonus. Myath spends 7,534 seconds on 46,640 base EXP.
    player->setClassJob( Job::Lancer );
    player->setLevel( 35 );
    player->setClassJob( Job::Blackmage );
    player->setLevel( 54 );
    player->setCurrentExp( 0 );
    rest.seconds = 604800;
    if( mgr.onGainExp( *player, 46640, Source::Monster, 123 ) != 69960 || rest.seconds != 597266 )
      return false;
    // Recorded base 360 at +50% rest and +0/20/25/30/40% chain.
    if( mgr.onGainExp( *player, 360, Source::Monster, 123, 0 ) != 540 ||
        mgr.onGainExp( *player, 360, Source::Monster, 123, 20 ) != 612 ||
        mgr.onGainExp( *player, 360, Source::Monster, 123, 25 ) != 630 ||
        mgr.onGainExp( *player, 360, Source::Monster, 123, 30 ) != 648 ||
        mgr.onGainExp( *player, 360, Source::Monster, 123, 40 ) != 684 ||
        mgr.onGainExp( *player, 360, Source::Reward, 123, 40 ) != 360 )
      return false;
    rest.seconds = 10000;
    player->setClassJob( Job::Miner );
    if( mgr.onGainExp( *player, 100, Source::Trade ) || rest.seconds != 10000 )
      return false;
    player->setLevel( 26 );
    if( mgr.onGainExp( *player, 100, Source::Trade ) != 150 || rest.seconds >= 10000 )
      return false;
    Logger::info( "Armoury, rested EXP, partial awards, sanctuary time and class changes passed" );
    return true;
  }

  static bool testMapDiscovery( InstanceContent& instance )
  {
    using namespace Network::Packets;
    auto player = Entity::make_Player();
    player->setId( 0x10000004 );
    player->setClassJob( Common::ClassJob::Lancer );
    player->setLevel( 20 );
    player->setCurrentExp( 0 );
    player->setTerritoryId( instance.getGuId() );
    player->setTerritoryTypeId( instance.getTerritoryTypeId() );
    Network::GameConnection connection( std::make_shared< Network::Hive >(), nullptr );
    FFXIVARR_PACKET_RAW request{};
    const auto header = sizeof( FFXIVARR_IPC_HEADER );
    request.data.resize( header + 16 );
    request.data[ 2 ] = 0x94;
    request.data[ 3 ] = 1;
    // Complete floor one, visit floors two and three, then repeat the same section.
    for( uint32_t layout : { 4148994u, 4148991u, 2789690u, 4143124u, 4143134u } )
    {
      std::memcpy( request.data.data() + header, &layout, sizeof( layout ) );
      connection.newDiscoveryHandler( request, *player );
    }
    const auto& bits = player->getDiscoveryBitmask();
    if( bits[ 26 ] != 0x86 || bits[ 27 ] != 0x10 || player->getCurrentExp() )
      return false;

    auto& mgr = Common::Service< Manager::PlayerMgr >::ref();
    const auto rate = OfflineRules::get().explorationExp;
    // Central Shroud has 13 sections. Pay the completion bonus exactly once.
    for( int i = 1; i <= 13; ++i )
    {
      mgr.onDiscoverArea( *player, 4, i );
      mgr.onDiscoverArea( *player, 4, i );
      if( player->getCurrentExp() != i * OfflineRules::scale( 283, rate ) +
          ( i == 13 ? OfflineRules::scale( 2830, rate ) : 0 ) )
        return false;
    }
    auto saved = bits;
    mgr.onDiscoverArea( *player, 2, 1 ); // no discovery slot
    mgr.onDiscoverArea( *player, 4, 16 );
    mgr.onDiscoverArea( *player, 4, 14 ); // outside the map mask
    mgr.onDiscoverArea( *player, 212, 32 );
    if( saved != bits )
      return false;

    player->setLevel( 53 );
    player->setCurrentExp( 0 );
    mgr.onDiscoverArea( *player, 212, 25 );
    player->setLevel( 54 );
    mgr.onDiscoverArea( *player, 214, 1 );
    if( bits[ 367 ] != 2 || bits[ 372 ] != 2 || player->getCurrentExp() != 2 * OfflineRules::scale( 2810, rate ) )
      return false;
    Logger::info( "Map discovery passed across Copperbell floors, ARR field completion and captured level 53/54 rewards" );
    return true;
  }

  static bool testCopperbellGrates( InstanceContent& instance )
  {
    // Follow the track out of Kottos's room, across both Errant Soul
    // positions, then around the bend to the second lift.
    auto nav = instance.getNaviProvider();
    if( !nav )
      return false;
    CompanionNavigation crowd( nav );
    Common::Vector3 pos{ 43.375f, -9.925f, -66.f };
    if( !crowd.place( 0, pos, pos, pos ) )
      return false;
    const Common::Vector3 points[]{
      { 44.57f, -9.96f, -30.38f }, { 48.80f, -9.96f, -28.94f },
      { 56.f, -9.925f, -21.f }, { 58.f, -9.925f, -6.f }
    };
    uint64_t now = 100;
    for( const auto& goal : points )
    {
      Common::Vector3 destination;
      if( !nav->isPointReachable( pos, goal ) || !nav->isPointReachable( goal, pos ) ||
          !crowd.walkTo( 0, goal, 6.f, destination ) )
      {
        Logger::error( "Copperbell grate path blocked at {}, {}", goal.x, goal.z );
        return false;
      }
      for( int step = 0; step < 150 && Common::Util::distance( pos, goal ) > 0.8f; ++step )
      {
        crowd.update( now += 100, {} );
        if( !crowd.sample( 0, pos ) || std::abs( pos.y - goal.y ) > 0.6f )
          return false;
      }
      if( Common::Util::distance( pos, goal ) > 0.8f )
      {
        Logger::error( "Copperbell grate traversal stopped at {}, {}, {}", pos.x, pos.y, pos.z );
        return false;
      }
    }
    Logger::info( "Copperbell companion grate crossing and bidirectional enemy paths passed" );
    return true;
  }

  static bool testTotoRakSlimeCombat( InstanceContent& instance, uint64_t& now )
  {
    auto enemy = instance.getActiveBNpcByLayoutId( 1513702 );
    if( !enemy )
      return false;
    auto lancer = makeCombatTarget( enemy );
    lancer->setLevel( 24 );
    lancer->calculateStats();
    lancer->resetHp();
    lancer->setTp( 1000 );
    lancer->setPos( enemy->getPos() + Common::Vector3{ 0.f, 0.f, 1.f }, false );
    instance.pushActor( lancer );
    enemy->addInRangeActor( lancer );
    lancer->addInRangeActor( enemy );
    lancer->face( enemy->getPos() );

    SimulationClock::Scope clock( now );
    Common::Service< Scripting::ScriptMgr >::ref().onInstanceUpdate( instance, now );
    auto slow = lancer->getStatusEffectById( 67 );
    if( !slow || lancer->hasStatusEffectByFlag( Common::StatusEffectFlag::LockMovement ) )
      return false;

    // This enemy detects running players by sound. Let its own AI choose and attack the target.
    lancer->setRunning( true );
    enemy->update( now );
    lancer->setRunning( false );
    if( enemy->hateListGetHighest() != lancer )
      return false;
    const auto hp = lancer->getHp();
    const auto mobHp = enemy->getHp();
    if( !Common::Service< Manager::ActionMgr >::ref().handleTargetedAction( *lancer, 75, enemy->getId(), 1 ) )
      return false;
    for( int step = 0; step < 60 && lancer->getHp() == hp; ++step )
    {
      clock.advance( 100 );
      enemy->update( now += 100 );
      Common::Service< Manager::TaskMgr >::ref().update( now );
    }
    const bool tradedHits = enemy->getHp() < mobHp && lancer->getHp() < hp && lancer->getStatusEffectById( 67 ) == slow;
    Logger::info( "Toto-Rak slime combat with Leaden, enemy HP {} -> {}, lancer HP {} -> {}", mobHp, enemy->getHp(), hp, lancer->getHp() );
    enemy->deaggro( lancer );
    instance.removeActor( lancer );
    return tradedHits;
  }

  static bool testArenaIntro( InstanceContent& instance, const std::string& key, uint64_t& now )
  {
    auto fail = [&]( int line ) {
      Logger::error( "{} arena intro failed at line {}", key, line );
      return false;
    };
    auto& events = Common::Service< Manager::EventMgr >::ref();
    const auto director = instance.getDirectorId();
    auto fight = instance.getEncounter( key );
    const auto inside = key == "Tioman" ? Common::Vector3{ -91.02f, 344.26f, -356.99f } : fight->getArenaCenter();
    const auto outside = inside + Common::Vector3{ 0.f, 100.f, 0.f };
    auto first = Entity::make_Player();
    auto second = Entity::make_Player();
    first->setId( 0x1000000a );
    second->setId( 0x1000000b );
    for( auto& player : { first, second } )
    {
      player->initInventory();
      player->setTerritoryId( instance.getGuId() );
      player->setTerritoryTypeId( instance.getTerritoryTypeId() );
      player->setIsLogin( false );
      player->setHp( 100 );
      player->setPos( outside, false );
      if( !instance.isPlayerBound( player->getId() ) && !instance.bindPlayer( player->getId() ) )
        return fail( __LINE__ );
      instance.pushActor( player );
      player->setLoadingComplete( true );
    }
    auto tick = [&] { instance.getDungeon().update( now += 100 ); };
    auto finish = [&]( Entity::Player& player ) {
      auto event = player.getEvent( director );
      if( !event || !event->isCutscene() || !event->acceptsReturn( 3 ) ||
          event->getEventType() != Event::EventHandler::GameProgress || event->getEventParam() != 1 )
        return fail( __LINE__ );
      events.handleReturnEventScene( player, director, 3, 0, 1, { 0 } );
      events.checkEvent( player, director );
      return !player.getEventCount() && !player.isInCutscene();
    };
    tick();
    if( first->getEventCount() || second->getEventCount() )
      return fail( __LINE__ );
    first->setPos( inside, false );
    second->setLoadingComplete( false );
    tick();
    auto gyges = key == "Gyges" ? fight->getBNpc( 2790304 ) : nullptr;
    if( key == "Gyges" && ( !gyges || !instance.getDungeon().watchingBossIntro( *gyges ) ) )
      return fail( __LINE__ );
    if( !finish( *first ) || second->getEventCount() )
      return fail( __LINE__ );
    if( gyges && instance.getDungeon().watchingBossIntro( *gyges ) )
      return fail( __LINE__ );
    first->setPos( outside, false );
    second->setLoadingComplete( true );
    events.eventStart( *second, second->getId(), director, Event::EventHandler::GameProgress, 1, 0 );
    tick();
    if( second->isInCutscene() || second->getEventCount() != 1 )
      return fail( __LINE__ );
    events.eventFinish( *second, director, 1 );
    if( gyges )
    {
      // The late viewer must not open a scene mid-pull or at the
      // checkpoint after a wipe. The original viewer already saw it.
      first->setPos( inside, false );
      fight->onEnterRange( first );
      gyges->aggro( first );
      fight->setStatus( Encounter::EncounterStatus::ACTIVE );
      tick();
      if( first->getEventCount() || second->getEventCount() )
        return fail( __LINE__ );
      fight->setStatus( Encounter::EncounterStatus::FAIL );
      first->setPos( outside, false );
      tick();
      if( first->getEventCount() || second->getEventCount() )
        return fail( __LINE__ );
      second->setPos( inside, false );
    }
    tick();
    if( !finish( *second ) )
      return fail( __LINE__ );
    first->setPos( inside, false );
    tick();
    if( first->getEventCount() || second->getEventCount() || fight->getStatus() != Encounter::EncounterStatus::IDLE )
      return fail( __LINE__ );
    for( auto& player : { first, second } )
    {
      instance.removeActor( player );
    }
    Logger::info( "Arena introduction passed for {}", key );
    return true;
  }

  static bool testDungeon( InstanceContent& instance, const std::string& name, bool solveScales = true )
  {
    using namespace Sapphire::World::Encounter;
    auto failed = [ & ]( int line ) {
      Logger::error( "{} route failed at line {}", name, line );
      return false;
    };
    auto& dungeon = instance.getDungeon();
    auto pPlayer = Entity::make_Player();
    pPlayer->initInventory();
    pPlayer->setId( 0x10000003 );
    pPlayer->setTerritoryId( instance.getGuId() );
    pPlayer->setTerritoryTypeId( instance.getTerritoryTypeId() );
    if( name == "copperbell" )
    {
      pPlayer->setClassJob( Common::ClassJob::Lancer );
      pPlayer->setLevel( 17 );
    }
    pPlayer->setHp( 100 );
    pPlayer->setIsLogin( false );
    if( InitZonePacket( *pPlayer, instance ).data().Flag != 0x0A )
      return failed( __LINE__ );
    if( !instance.bindPlayer( pPlayer->getId() ) )
      return failed( __LINE__ );
    // Some wipe tests remove the original actor, which terminates an
    // empty instance. Reserve the two movie viewers until the final arena.
    if( World::dutyBossIntro( instance.getInstanceContentId(), {}, true ).movie &&
        ( !instance.bindPlayer( 0x1000000a ) || !instance.bindPlayer( 0x1000000b ) ) )
      return failed( __LINE__ );
    instance.setState( InstanceContentState::DutyInProgress );
    if( !dungeon.getCoffers( *pPlayer ).empty() )
      return failed( __LINE__ );
    auto now = Common::Util::getTimeMs();
    auto tick = [ & ] {
      if( name == "copperbell" )
        instance.getNaviProvider()->update( 0.1f );
      dungeon.update( now += 100 );
      if( name == "navel" || name == "theNavelHard" )
        Common::Service< Scripting::ScriptMgr >::ref().onInstanceUpdate( instance, now );
    };
    // Check access while each set of gates is still in its actual duty state.
    Common::Vector3 approach{ 257.3f, 87.f, -99.5f };
    auto walkToCastrum = [&]( const std::string& object ) {
      auto nav = instance.getNaviProvider();
      if( !nav )
        return false;
      for( int i = 0; i < 60; ++i )
        nav->update( 0.1f );
      if( object == "Searchlightterminal_2" )
        approach = { -11.41047f, 56.64697f, 205.5136f }; // disposal chute landing
      const auto pos = instance.getEObjByName( object )->getPos();
      for( float radius : { 0.f, 2.f, 4.f, 6.f } )
        for( int i = 0; i < ( radius ? 12 : 1 ); ++i )
        {
          const float a = i * 0.523599f;
          Common::Vector3 point{ pos.x + radius * std::cos( a ), pos.y, pos.z + radius * std::sin( a ) };
          if( nav->isPointReachable( approach, point ) )
          {
            approach = point;
            return true;
          }
        }
      Logger::error( "Castrum walk blocked to {} from {}, {}, {}", object, approach.x, approach.y, approach.z );
      return false;
    };
    auto use = [ & ]( const std::string& key, bool cancel = false ) {
      auto pObject = instance.getEObjByName( key );
      pPlayer->setPos( pObject->getPos(), false );
      auto& events = Common::Service< Manager::EventMgr >::ref();
      auto eventId = instance.getDirectorId();
      if( name == "copperbell" || name == "totorak" || name == "haukke" || name == "brayflox" ||
          name == "stoneVigil" || name == "castrumMeridianum" )
      {
        const auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::EObj >( pObject->getBaseId() );
        if( !row )
          throw std::runtime_error( "Missing dungeon interaction data" );
        eventId = row->data().EventHandler;
        if( key == "Strongroomgate" && eventId != 0x000F00DB )
          throw std::runtime_error( "Unexpected Stone Vigil gate handler" );
        if( ( name == "copperbell" && key == "Tinykey" && eventId != 0x000F0008 ) || ( key == "Sealedblastingdoor" && eventId != 0x000F000A ) )
          throw std::runtime_error( "Unexpected Copperbell key or door handler" );
      }
      events.eventStart( *pPlayer, pObject->getId(), eventId, Event::EventHandler::Talk, 0, 0 );
      instance.onTalk( *pPlayer, eventId, pObject->getId() );
      events.checkEvent( *pPlayer, eventId );
      if( auto cast = pPlayer->getCurrentAction() )
      {
        if( name == "copperbell" && ( !pPlayer->getEvent( eventId ) || !pPlayer->getEvent( eventId )->isEventAction() ||
                                     pPlayer->getEvent( eventId )->getActorId() != pObject->getId() ) )
          throw std::runtime_error( "Copperbell cast lost its interaction target" );
        if( ( name != "tamtara" && name != "copperbell" && name != "totorak" && name != "haukke" &&
              !( name == "castrumMeridianum" && key != "Disposalchute" && cast->getCastTime() == 2000 ) &&
              !( name == "stoneVigil" && key.find( "Bertha" ) == 0 && cast->getCastTime() == 2000 ) ) ||
            cast->getId() != 24 || !cast->getCastTime() || pObject->getPermissionInvisibility() )
          throw std::runtime_error( "Invalid dungeon interaction" );
        if( cancel )
          cast->interrupt();
        else
          cast->execute();
        pPlayer->setCurrentAction( nullptr );
      }
      else if( cancel )
        throw std::runtime_error( "Expected a cancellable objective" );
      if( name == "copperbell" && pPlayer->getEvent( eventId ) )
        throw std::runtime_error( "Copperbell interaction was left active" );
    };
    if( name == "pharosSirius" )
    {
      auto crystal = instance.getActiveBNpcByLayoutId( 4378208 );
      auto bird = instance.getActiveBNpcByLayoutId( 4392443 );
      if( !crystal || !crystal->isDungeonHazard() )
        return failed( __LINE__ );
      if( !bird || !bird->isDungeonHazard() )
        return failed( __LINE__ );
      if( !instance.getActiveBNpcByLayoutId( 4391141 ) || !instance.getActiveBNpcByLayoutId( 4489396 ) )
        return failed( __LINE__ );
      const auto entry = pPlayer->getPos();
      use( "Aethervalve" );
      if( instance.getEObjByName( "Aethervalve" )->getState() != 5 || instance.getActiveBNpcByLayoutId( 4391141 ) ||
          !instance.getActiveBNpcByLayoutId( 4489396 ) )
        return failed( __LINE__ );
      use( "Aethervalve_1" );
      if( instance.getEObjByName( "Aethervalve_1" )->getState() != 5 || instance.getActiveBNpcByLayoutId( 4489396 ) )
        return failed( __LINE__ );
      pPlayer->setPos( entry, false );
      Logger::info( "Pharos Sirius staircase hazards and independent valves passed" );
    }
    auto path = "dungeons/" + name + "/";
    std::ifstream input( "data/encounterTimelines/" + path + "route.json" );
    auto route = nlohmann::json::parse( input );
    const auto contentId = instance.getInstanceContentId();
    const bool guildhest = contentId >= 10000 && contentId < 20000;
    auto gateMatches = [ & ]( const std::string& key, bool locked ) {
      auto gate = instance.getEObjByName( key );
      return gate && gate->isCollisionEnabled() == locked && ( gate->getPermissionInvisibility() == 0 ) == locked;
    };
    if( name == "stoneVigil" )
    {
      for( auto seal : { "sgvf_w_lvd_b0118_r1d1", "sgvf_w_lvd_b0118", "sgvf_w_lvd_b0118_r1d1_1" } )
        if( !gateMatches( seal, false ) || instance.getEObjByName( seal )->getPermissionInvisibility() != 7 )
          return failed( __LINE__ );
      if( !gateMatches( "sgbg_r1d1_t1_fwal1", true ) || !gateMatches( "sgbg_r1d1_t1_fwal1_1", true ) ||
          !gateMatches( "Strongroomgate", true ) || dungeon.getCheckpoint() )
        return failed( __LINE__ );
      // Check both edges. A rotated collision box still blocks the center.
      auto nav = instance.getNaviProvider();
      if( !nav )
        return failed( __LINE__ );
      for( auto key : { "sgbg_r1d1_t1_fwal1", "sgbg_r1d1_t1_fwal1_1", "sgvf_w_lvd_b0118" } )
      {
        const auto gate = instance.getEObjByName( key );
        const auto center = gate->getPos() + Common::Vector3{ 0.f, 1.f, 0.f };
        const bool fire = gate->getName() != "sgvf_w_lvd_b0118";
        const Common::Vector3 along = fire ? Common::Vector3{ 4.f, 0.f, 0.f } : Common::Vector3{ 0.f, 0.f, 4.f };
        const Common::Vector3 across = fire ? Common::Vector3{ 0.f, 0.f, 2.f } : Common::Vector3{ 2.f, 0.f, 0.f };
        const auto blocked = [&]( const Common::Vector3& p ) { return nav->blocksSight( p - across, p + across ); };
        gate->setBarrier( true );
        if( !blocked( center - along ) || !blocked( center + along ) )
          return failed( __LINE__ );
        gate->setBarrier( false );
        if( blocked( center - along ) || blocked( center + along ) )
          return failed( __LINE__ );
        gate->setBarrier( fire );
      }
    }
    if( name == "brayflox" )
    {
      use( "RunstopHeadgate" );
      if( !gateMatches( "RunstopHeadgate", true ) || instance.getDirectorVar( 0 ) )
        return failed( __LINE__ );
      const auto talk = [&] {
        auto& events = Common::Service< Manager::EventMgr >::ref();
        events.eventStart( *pPlayer, 4000399, 0x00190001, Event::EventHandler::Talk, 0, 0 );
        instance.onTalk( *pPlayer, 0x00190001, 4000399 );
        events.checkEvent( *pPlayer, 0x00190001 );
      };
      talk();
      if( instance.getDirectorVar( 0 ) )
        return failed( __LINE__ );
      pPlayer->setPos( { 20.643f, 7.106f, 27.791f }, false );
      talk();
      talk();
      if( instance.getDirectorVar( 0 ) != 1 || !gateMatches( "RunstopHeadgate", true ) )
        return failed( __LINE__ );
      // A ray across each end of the visible line should hit the seal only while closed.
      auto nav = instance.getNaviProvider();
      for( int i = 0; i < 4; ++i )
      {
        const auto key = i ? "sgvf_w_lvd_b0118_" + std::to_string( i ) : "sgvf_w_lvd_b0118";
        const auto wall = instance.getEObjByName( key );
        const auto line = instance.getEObjByName( "unknown_" + std::to_string( i + 2 ) );
        if( !nav || !wall || !line )
          return failed( __LINE__ );
        const float yaw = line->getRot();
        const auto placement = Common::Service< InstanceObjectCache >::ref().getEObj( line->getInstanceId() );
        if( !placement )
          return failed( __LINE__ );
        const auto& rot = placement->header.Transformation.Rotation;
        if( std::abs( yaw - Common::Util::eulerToDirection( { rot.x, rot.y, rot.z } ) ) > 0.001f )
          return failed( __LINE__ );
        const float reach = i == 0 ? 8.5f : 7.f;
        const Common::Vector3 along{ reach * std::cos( yaw ), 0.f, -reach * std::sin( yaw ) };
        const Common::Vector3 across{ std::sin( yaw ), 0.f, std::cos( yaw ) };
        const auto center = line->getPos() + Common::Vector3{ 0.f, 1.f, 0.f };
        const auto blocked = [&]( const Common::Vector3& point ) {
          return nav->blocksSight( point - across, point + across );
        };
        wall->setBarrier( true );
        if( !gateMatches( key, true ) || !blocked( center - along ) || !blocked( center + along ) )
          return failed( __LINE__ );
        wall->setBarrier( false );
        if( !gateMatches( key, false ) || blocked( center - along ) || blocked( center + along ) )
          return failed( __LINE__ );
      }
    }
    if( name == "stingingBack" && ( instance.getSequence() != 1 || instance.getDirectorVar( 0 ) != 1 ) )
      return false;
    auto counterAndFlags = [ & ]( uint8_t count, uint8_t objectives ) {
      return instance.getDirectorVar( 0 ) == count && instance.getDirectorVar( 1 ) == objectives;
    };
    if( name == "totorak" )
    {
      if( !gateMatches( "unknown_4", true ) || !gateMatches( "unknown_5", true ) ||
          !gateMatches( "sgpl_f1r1_subboss1wall", false ) || !gateMatches( "sgvf_w_lvd_b0118", false ) )
        return failed( __LINE__ );
      use( "Accusationchamberdoor" );
      use( "Magitekphotocell_10", true );
      if( !counterAndFlags( 0, 0 ) || !gateMatches( "Accusationchamberdoor", false ) )
        return failed( __LINE__ );
      uint8_t cells = 0;
      for( auto cell : { "Magitekphotocell_10", "Magitekphotocell_1", "Magitekphotocell" } )
      {
        use( cell );
        if( !counterAndFlags( ++cells, 0 ) )
          return failed( __LINE__ );
      }
      use( "Magitekphotocell" );
      use( "Magitekterminal" );
      if( !counterAndFlags( 3, 0 ) || !gateMatches( "unknown_4", true ) )
        return failed( __LINE__ );
    }
    if( name == "tamtara" )
    {
      if( instance.getEObjByName( "unknown_3" )->getRotUInt16() != 39808 ||
          instance.getEObjByName( "unknown_4" )->getRotUInt16() != 25922 ||
          instance.getEObjByName( "Sealedbarrier" )->getRotUInt16() != 54645 )
        return failed( __LINE__ );
      const auto ambient = EncounterDefinition::load( path + "Deepcroft" );
      if( !hasDeepcroftAction( ambient, 110, 341, 2400, 7800 ) ||
          !hasDeepcroftAction( ambient, 109, 967, 0, 3200 ) ||
          !hasDeepcroftAction( ambient, 147, 968, 0, 3100 ) ||
          !hasDeepcroftAction( ambient, 1271, 720, 7800, 9300 ) )
        return failed( __LINE__ );
      use( "Sealedbarrier" );
      if( !gateMatches( "Sealedbarrier", true ) || instance.getDirectorVar( 2 ) )
        return failed( __LINE__ );
      instance.updateSpawnPoints();
      auto enemy = instance.getActiveBNpcByLayoutId( 2372233 );
      if( !enemy || enemy->getMaxHp() != 1155 || monsterBaseExp( *enemy ) != 386 )
        return failed( __LINE__ );
      if( NpcSpawnPacket( *enemy, *pPlayer ).data().ActiveType != 3 ||
          instance.getEObjByName( "Shortcut" )->getPermissionInvisibility() != 7 )
        return failed( __LINE__ );
      use( "Cultistorb" );
      use( "Sealedbarrier" );
      if( !gateMatches( "sgvf_w_lvd_b0118_2", false ) || !gateMatches( "sgvf_w_lvd_b0118_3", false ) ||
          !gateMatches( "sgvf_w_lvd_b0118_4", false ) || !gateMatches( "sgvf_w_lvd_b0118", true ) ||
          !gateMatches( "sgvf_w_lvd_b0118_1", true ) || !gateMatches( "sgvf_w_lvd_b0118_5", false ) ||
          !gateMatches( "Sealedbarrier", true ) || instance.getEObjByName( "Cultistorb" )->getPermissionInvisibility() ||
          instance.getEObjByName( "sgvf_w_lvd_b0118_2" )->getPermissionInvisibility() != 7 ||
          instance.getDirectorVar( 0 ) != 0x3e || instance.getDirectorVar( 3 ) != 0 )
        return failed( __LINE__ );
    }
    else if( name == "copperbell" )
    {
      if( !testExperienceBonuses() || !testMapDiscovery( instance ) || !testCopperbellGrates( instance ) )
        return failed( __LINE__ );
      // Crossing the fifteen-minute mark offline must not emit a vote result.
      instance.updateState( now + 900001 );
      if( instance.getVoteState() || ( instance.getOptionFlags() & 4 ) ||
          instance.getState() != InstanceContentState::DutyInProgress )
        return failed( __LINE__ );
      instance.updateSpawnPoints();
      for( auto layout : { 4023381u, 4023431u } )
      {
        auto enemy = instance.getActiveBNpcByLayoutId( layout );
        if( !enemy || enemy->getMaxHp() != 1239 || enemy->getHp() != 1239 ||
            monsterBaseExp( *enemy ) != 476 ||
            NpcSpawnPacket( *enemy, *pPlayer ).data().ActiveType != 3 )
          return failed( __LINE__ );
        if( layout == 4023381 )
        {
          const auto before = pPlayer->getCurrentExp();
          auto& mgr = Common::Service< Manager::PlayerMgr >::ref();
          mgr.onMonsterKill( *pPlayer, *enemy, monsterBaseExp( *enemy ) );
          if( pPlayer->getCurrentExp() - before != OfflineRules::scale( 476, OfflineRules::get().monsterExp ) )
            return failed( __LINE__ );
        }
      }
      if( instance.getEObjByName( "Tinykey" ) || instance.getEObjByName( "Tinykey_1" ) ||
          instance.getEObjByName( "Firesand_2" ) || instance.getEObjByName( "Firesand_3" ) )
        return failed( __LINE__ );
      for( auto key : { "Firesand", "Firesand_1", "Firesand_4", "Firesand_5", "Powderchamber", "Powderchamber_1",
                        "Powderchamber_2", "Blastingdevice", "Blastingdevice_1", "Blastingdevice_2" } )
        if( !instance.getEObjByName( key ) || instance.getEObjByName( key )->getPermissionInvisibility() )
          return failed( __LINE__ );
      // The outside lever must be present in CreateObject even if the player
      // streams the lift in before the sealed door has been unlocked.
      for( const auto& step : route.at( "steps" ) )
        if( step.contains( "lift" ) )
        {
          const auto& upper = step.at( "lift" ).at( "floors" ).at( 0 );
          auto gate = instance.getEObjByName( upper.at( "gate" ) );
          if( gate->getPermissionInvisibility() != 7 || gate->isCollisionEnabled() ||
              instance.getEObjByName( upper.at( "call" ) )->getPermissionInvisibility() ||
              instance.getEObjByName( upper.at( "lever" ) )->getPermissionInvisibility() )
            return failed( __LINE__ );
        }
      use( "Sealedblastingdoor" );
      if( !gateMatches( "Sealedblastingdoor", true ) )
        return failed( __LINE__ );
      auto guards = instance.getEncounter( "Gatekeepers" );
      for( auto layout : { 4021731u, 4021732u, 4021733u } )
      {
        auto guard = guards->getBNpc( layout );
        if( !guard || guard->getMaxHp() != 1239 || guard->getHp() != 1239 )
          return failed( __LINE__ );
      }
      // Reproduce the live kill order. The second coblyn is still alive at pickup.
      auto coblyn = guards->getBNpc( 4021733 );
      coblyn->takeDamage( coblyn->getHp(), false );
      tick();
      if( instance.getEObjByName( "Tinykey" ) )
        return failed( __LINE__ );
      auto spriggan = guards->getBNpc( 4021731 );
      auto deathPos = spriggan->getPos() + Common::Vector3{ -5.f, 0.f, 3.f };
      spriggan->setPos( deathPos, false );
      spriggan->takeDamage( spriggan->getHp(), false );
      tick();
      auto drop = instance.getEObjByName( "Tinykey" );
      if( !drop || drop->getPermissionInvisibility() || drop->getInstanceId() != 2790159 ||
          Common::Util::distance( deathPos, drop->getPos() ) > 0.01f || !dungeon.isCurrentObjective( "Tinykey" ) )
        return failed( __LINE__ );
    }
    if( contentId == 10003 )
    {
      use( "Ironlever" );
      use( "Ironlever_1" );
      if( !gateMatches( "unknown_1", true ) || !gateMatches( "unknown_2", true ) || !gateMatches( "unknown_3", true ) )
        return failed( __LINE__ );
    }
    if( contentId == 9 && !solveScales )
    {
      auto& rewards = route.at( "treasure" );
      rewards.erase( std::remove_if( rewards.begin(), rewards.end(), []( const auto& entry ) {
        return entry.contains( "objective" );
      } ), rewards.end() );
    }
    unsigned firesand = 0;
    // Drop hate and simulate a wipe with another patrol still alive in the next room.
    auto checkVigilTrap = [&]( Common::Vector3 trigger, std::array< uint32_t, 3 > layouts ) {
      const bool ice = layouts[ 1 ] != 0;
      const bool rotated = !ice && layouts[ 0 ] != 4240190;
      Logger::info( "Testing Stone Vigil range for layout {}", layouts[ 0 ] );
      const auto outside = trigger + ( rotated ? Common::Vector3{ 4, 0, 0 } : Common::Vector3{ 0, 0, 4 } );
      pPlayer->setPos( outside, false );
      if( !instance.getPlayer( pPlayer->getId() ) )
        instance.pushActor( pPlayer );
      tick();
      if( instance.getActiveBNpcByLayoutId( layouts[ 0 ] ) )
        return failed( __LINE__ );
      auto gust = ice ? instance.getEObjByName( layouts[ 0 ] == 4004499 ? "Blizzard1" :
                                               layouts[ 0 ] == 4002759 ? "Blizzard2" : "Blizzard3" ) : nullptr;
      if( ice && ( !gust || gust->getPermissionInvisibility() != 7 || gust->getAnimation() != 2 ) )
        return failed( __LINE__ );
      pPlayer->setPos( trigger, false );
      tick();
      if( ice )
      {
        if( !gust || gust->getPermissionInvisibility() || gust->getAnimation() != 3 )
          return failed( __LINE__ );
        now += 1800;
        tick();
        if( gust->getPermissionInvisibility() || gust->getAnimation() != 3 )
          return failed( __LINE__ );
        tick();
        if( gust->getPermissionInvisibility() != 7 || gust->getAnimation() != 2 )
          return failed( __LINE__ );
      }
      for( auto layout : layouts )
      {
        if( !layout )
          break;
        auto mob = instance.getActiveBNpcByLayoutId( layout );
        if( !mob || mob->getBNpcBaseId() != ( ice ? 1465 : 1460 ) )
          return failed( __LINE__ );
        if( ice )
        {
          const auto spawn = NpcSpawnPacket( *mob, *pPlayer ).data();
          if( mob->getMaxHp() != ( layouts[ 0 ] == 4004499 ? 5577 : 3820 ) || mob->getAutoAttackId() ||
              mob->hateListGetHighest() != pPlayer || mob->hasFlag( Entity::Invisible | Entity::Untargetable ) ||
              spawn.LayoutId != layout || spawn.NpcId != 1465 || !spawn.ModelCharaId || spawn.NameId != 114 )
            return failed( __LINE__ );
          mob->takeDamage( mob->getHp(), false );
          instance.removeActor( mob );
        }
        else
        {
          auto cast = mob->getCurrentAction();
          if( !cast || cast->getId() != 1021 || cast->getCastTime() != 1000 || mob->getMaxHp() != 1837 ||
              !mob->hasFlag( Entity::Untargetable ) || !mob->isFacingTarget( *pPlayer, 0.9f ) )
          {
            Logger::error( "Wyvern HP {} cast {} time {} rotation {} flags {}", mob->getMaxHp(), cast ? cast->getId() : 0,
                           cast ? cast->getCastTime() : 0, mob->getRot(), mob->getFlags() );
            return failed( __LINE__ );
          }
          now += 4600;
          tick();
        }
      }
      pPlayer->setPos( outside, false );
      tick();
      pPlayer->setPos( trigger, false );
      tick();
      return !instance.getActiveBNpcByLayoutId( layouts[ 0 ] );
    };
    auto splitPull = [&]( const char* group, uint32_t first, uint32_t last ) {
      auto pack = instance.getEncounter( group );
      if( !pack || !pack->getBNpc( first ) || !pack->getBNpc( last ) )
        return false;
      auto enemy = pack->getBNpc( first );
      auto survivor = pack->getBNpc( last );
      pPlayer->setPos( enemy->getPos(), false );
      enemy->aggro( pPlayer );
      tick();
      enemy->takeDamage( enemy->getHp(), false );
      tick();
      now += 15000;
      tick();
      pack->reset();
      tick();
      return !enemy->isAlive() && ( !pack->getBNpc( first ) || !pack->getBNpc( first )->isAlive() ) &&
             pack->getBNpc( last ) == survivor && survivor->isAlive() && pack->getStatus() != EncounterStatus::SUCCESS;
    };
    if( contentId == 13 )
    {
      tick();
      auto patrol = instance.getActiveBNpcByLayoutId( 4000401 );
      if( !patrol || patrol->getMaxHp() != 645000 || !patrol->hasStatusEffect( 325 ) || patrol->getBNpcBaseId() != 1540 ||
          instance.getActiveBNpcByLayoutId( 70001301 ) )
        return failed( __LINE__ );
      const auto origin = patrol->getPos();
      using Controller = AI::Controller::Controller;
      auto controller = patrol->getController();
      const auto points = instance.getServerPathPoints( 4235920 );
      if( !controller || points.size() != 11 || Common::Util::distance( origin, points.back() ) > 0.1f )
        return failed( __LINE__ );
      const auto& route = controller->getPath();
      // A regular patrol interrupted while heading from 7 to 6 must not
      // reverse course just because the chase ends at 7.
      auto guard = instance.createBNpcFromLayoutIdNoPush( 4000401, 100, Common::BNpcType::Enemy );
      if( !guard || !guard->getController() )
        return failed( __LINE__ );
      auto& interrupted = guard->getController()->getPath();
      guard->setPos( points[ 7 ], false );
      interrupted.m_currPointIndex = 7;
      interrupted.m_isReversePath = true;
      if( !interrupted.advancePoint() )
        return failed( __LINE__ );
      Entity::GameObjectPtr actor = guard;
      AI::Fsm::StateResumePath resume;
      resume.onEnter( actor );
      if( interrupted.m_currPointIndex != 6 || !interrupted.m_isReversePath ||
          Common::Util::distance( guard->getRoamTargetPos(), points[ 6 ] ) > 0.01f )
        return failed( __LINE__ );
      resume.onExit( actor );
      const auto previous = route.m_currPointIndex;
      controller->followServerPath( 0, Controller::IgnoreNavmesh );
      if( route.m_serverPathId != 4235920 || !route.m_active || !route.m_isReversePath ||
          route.m_currPointIndex != previous || route.m_points.size() != points.size() )
        return failed( __LINE__ );
      for( int i = 0; i < 300 && patrol->hasStatusEffect( 325 ); ++i )
        tick();
      if( patrol->hasStatusEffect( 325 ) || patrol->getInvincibilityType() != Common::InvincibilityStayAlive ||
          Common::Util::distance( origin, patrol->getPos() ) < 20.f )
        return failed( __LINE__ );

      const Common::Vector3 crystal{ 112.013f, -3.877f, 176.042f };
      auto tank = makeCombatTarget( patrol );
      tank->setClassJob( Common::ClassJob::Marauder );
      tank->setLevel( 46 );
      equipAdventurer( *tank, {} );
      tank->setPos( crystal, false );
      instance.pushActor( tank );
      tank->resetHp();
      patrol->addInRangeActor( tank );
      auto pulse = [&]( float offset, unsigned damage ) {
        tank->setPos( crystal + Common::Vector3{ offset, 0.f, 0.f }, false );
        tick();
        const auto before = tank->getHp();
        const auto used = Common::Service< Manager::ActionMgr >::ref().handleTargetedAction(
          *patrol, 1114, patrol->getId(), 0, 1001 );
        resolveActionResults( 1114 );
        Logger::info( "Eyes on Me at {} yalms, HP {} -> {}", offset, before, tank->getHp() );
        return used && before > damage && before - tank->getHp() == damage;
      };
      if( !pulse( 8.9f, 101 ) || !tank->hasStatusEffect( 322 ) ||
          std::abs( tank->getModifier( Common::ParamModifier::DamageTakenPercent ) - 0.2f ) > 0.001f )
        return failed( __LINE__ );
      if( !pulse( 9.1f, 1001 ) || tank->hasStatusEffect( 322 ) )
        return failed( __LINE__ );
      patrol->onActionHostile( tank, 10 );
      patrol->aggro( tank );
      tank->resetHp();
      tank->setPos( crystal, false );
      // Let the patrol itself fire the next pulse as it crosses the tank.
      for( int i = 0; i < 105; ++i )
        tick();
      resolveActionResults( 1114 );
      if( tank->getMaxHp() - tank->getHp() != 101 || !patrol->hasStatusEffect( 325 ) || patrol->hateListGetHighest() ||
          patrol->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
        return failed( __LINE__ );
      tank->setPos( origin, false );
      tick();
      patrol->removeInRangeActor( *tank );
      instance.removeActor( tank );
      // Cross the entrance crystal, turn at the end and come back.
      bool turned = false;
      for( int i = 0; i < 200 && !( turned && patrol->getPos().x > 40.f ); ++i )
      {
        now += 900;
        tick();
        turned |= patrol->getPos().x < 5.f;
      }
      if( !turned || patrol->getPos().x <= 40.f || patrol->hasStatusEffect( 325 ) )
        return failed( __LINE__ );
      // At map X14.1 Y14.5 the native door must stream in open even when
      // the party skips terminal I. III and IV are on the far side.
      auto gullet = instance.getEObjByName( "GulletGate" );
      if( !gateMatches( "GulletGate", false ) || gullet->getBaseId() != 2000066 ||
          gullet->getInstanceId() != 4229634 || gullet->getBoundInstanceId() != 3328664 ||
          gullet->getState() != eDoorState::Open || gullet->getPermissionInvisibility() != 7 ||
          Common::Util::distance( gullet->getPos(), { 144.02f, -6.835f, 162.f } ) > 0.1f )
        return failed( __LINE__ );
      auto taulurdGate = instance.getEObjByName( "TaulurdGate" );
      if( !gateMatches( "TaulurdGate", false ) || taulurdGate->getBaseId() != 2000487 ||
          taulurdGate->getInstanceId() != 4233750 || taulurdGate->getBoundInstanceId() != 4184823 ||
          taulurdGate->getState() != eDoorState::Open || taulurdGate->getPermissionInvisibility() != 7 ||
          instance.getEObjByName( "CellGate" )->getState() != eDoorState::Closed ||
          instance.getEObjByName( "Grandhallgate" )->getState() != eDoorState::Closed )
        return failed( __LINE__ );
      Logger::info( "Darkhold Gullet and Taulurd gates open, cell and Grand Hall initially closed" );
      // Entry pads are lit immediately, even before a pull. The last two are behind Taulurd.
      for( auto pad : { "MagitekterminalI", "MagitekterminalIII", "MagitekterminalIV" } )
      {
        auto object = instance.getEObjByName( pad );
        if( !object || object->getPermissionInvisibility() || object->getAnimation() != 3 || !dungeon.isCurrentObjective( pad ) )
          return failed( __LINE__ );
      }
      if( !gateMatches( "CellGate", true ) || !gateMatches( "Grandhallgate", true ) ||
          !gateMatches( "HoldGate", true ) || !instance.getEObjByName( "MagitekterminalVIII" )->getPermissionInvisibility() )
        return failed( __LINE__ );
      instance.pushActor( pPlayer );
      if( !splitPull( "DeepCells", 4000416, 4000475 ) || !splitPull( "GrandHall", 4000470, 4333773 ) )
        return failed( __LINE__ );
    }
    auto holdPad = [&]( const std::string& key ) {
      auto pad = instance.getEObjByName( key );
      if( !pad || pad->getPermissionInvisibility() || pad->getAnimation() != 3 )
        return false;
      pPlayer->setPos( pad->getPos(), false );
      dungeon.interact( *pPlayer, *pad );
      tick();
      if( pad->getAnimation() != 3 || pad->getState() != 18 || pad->getPermissionInvisibility() || !dungeon.isCurrentObjective( key ) )
        return false;
      now += 3000;
      pPlayer->setPos( pad->getPos() + Common::Vector3{ 5, 0, 0 }, false );
      tick();
      if( pad->getAnimation() != 3 || pad->getState() != 3 )
        return false;
      pPlayer->setPos( pad->getPos(), false );
      tick();
      for( int i = 0; i < 99; ++i )
      {
        tick();
        if( pad->getAnimation() != 3 || pad->getState() != 18 || pad->getPermissionInvisibility() )
          return false;
      }
      if( !dungeon.isCurrentObjective( key ) )
        return false;
      tick();
      return pad->getAnimation() == 4 && pad->getPermissionInvisibility() == 7 && !dungeon.isCurrentObjective( key );
    };
    uint8_t manorFlags = 0;
    auto checkObjectives = [&]( uint8_t completed ) {
      if( contentId == 13 )
        return instance.getDirectorVar( 2 ) == ( completed & 7 ) &&
               instance.getDirectorVar( 3 ) == completed && !instance.getDirectorVar( 0 );
      if( contentId == 11 )
        return instance.getDirectorVar( 0 ) == completed &&
               instance.getDirectorVar( 1 ) == ( ( ( completed << 1 ) | 1 ) & 7 );
      return !completed || instance.getDirectorVar( 0 ) == completed;
    };
    if( contentId == 15 )
    {
      instance.updateSpawnPoints();
      auto medicus = instance.getActiveBNpcByLayoutId( 4324130 );
      auto eques = instance.getActiveBNpcByLayoutId( 4324128 );
      auto reaper = instance.getActiveBNpcByLayoutId( 4323012 );
      auto other = instance.getActiveBNpcByLayoutId( 4324107 );
      if( !medicus || !eques || !other || !reaper ||
          reaper->getAutoAttackId() || other->getAutoAttackId() != 870 ||
          medicus->getBNpcBaseId() != 1871 || medicus->getAutoAttackId() ||
          eques->getBNpcBaseId() != 1867 || eques->getBNpcNameId() != 2120 || eques->getAutoAttackId() != 871 )
        return failed( __LINE__ );

      AI::EnemySkills skills;
      skills.begin( medicus->getTerritoryTypeId(), medicus->getBNpcNameId(), medicus->getBNpcBaseId(),
                    medicus->getLayoutId(), medicus->getLevel() );
      const auto t = now;
      const AI::EnemySkill* aero = nullptr;
      const AI::EnemySkill* cure = nullptr;
      if( skills.ready( t, 100.f, 1.f, false ) ||
          !( aero = skills.ready( t + 1000, 100.f, 1.f, false ) ) ||
          aero->id != 969 || aero->delayMs != 1000 ||
          !( cure = skills.ready( t + 2200, 100.f, 100.f, true ) ) ||
          cure->id != 120 || cure->delayMs != 2200 )
        return failed( __LINE__ );

      const auto equesHp = eques->getHp();
      const auto medicusHp = medicus->getHp();
      const auto equesPos = eques->getPos();
      auto target = makeCombatTarget( medicus );
      target->setPos( medicus->getPos(), false );
      instance.pushActor( target );
      medicus->addInRangeActor( target );
      medicus->addInRangeActor( eques );
      eques->setPos( medicus->getPos(), false );
      eques->setHp( eques->getMaxHp() / 2 );
      eques->hateListClear();
      eques->setState( Entity::BNpcState::Idle );
      medicus->resetHp();

      const auto wounded = eques->getHp();
      if( skills.update( *medicus, *target, instance, t + 2450, 100.f ) ||
          eques->getHp() != wounded || medicus->getCurrentAction() )
        return failed( __LINE__ );
      medicus->hateListAdd( target, 1 );
      eques->hateListAdd( target, 1 );
      medicus->updateAggroTarget();
      eques->updateAggroTarget();
      medicus->setState( Entity::BNpcState::Combat );
      eques->setState( Entity::BNpcState::Combat );
      if( !medicus->hateListHasActor( target ) || !eques->hateListHasActor( target ) ||
          !skills.update( *medicus, *target, instance, t + 2700, 100.f ) )
        return failed( __LINE__ );
      if( auto cast = medicus->getCurrentAction() )
      {
        if( cast->getId() != 120 || cast->getTargetId() != eques->getId() )
          return failed( __LINE__ );
        cast->execute();
        medicus->setCurrentAction( nullptr );
      }
      resolveActionResults( 120 );
      if( eques->getHp() <= wounded )
        return failed( __LINE__ );

      medicus->hateListClear();
      eques->hateListClear();
      medicus->setTargetId( Common::INVALID_GAME_OBJECT_ID );
      eques->setTargetId( Common::INVALID_GAME_OBJECT_ID );
      medicus->setState( Entity::BNpcState::Idle );
      eques->setState( Entity::BNpcState::Idle );
      medicus->removeInRangeActor( *eques );
      medicus->removeInRangeActor( *target );
      instance.removeActor( target );
      eques->setHp( equesHp );
      eques->setPos( equesPos, false );
      medicus->setHp( medicusHp );
      Logger::info( "Castrum Medicus Cure, shared target and idle soldier filter passed" );
    }
    uint8_t expectedMask = 0;
    for( const auto& step : route.at( "steps" ) )
    {
      if( contentId == 15 && step.value( "encounter", std::string{} ) == "Searchlights" &&
          instance.getDirectorVar( 1 ) != 1 )
        return failed( __LINE__ );
      if( contentId == 30 )
      {
        const auto key = step.value( "encounter", std::string{} );
        const unsigned rescued = key == "FleeingTonberries" ? 0 : key == "SilverscalesStabler" ? 1 :
                                 key == "TonberryRefuge" ? 2 : 3;
        if( instance.getDirectorVar( 1 ) != rescued || instance.getDirectorVar( 3 ) != ( expectedMask >= 31 ? 2 : 0 ) )
          return failed( __LINE__ );
      }
      if( !checkObjectives( expectedMask ) )
        return failed( __LINE__ );
      if( step.contains( "objectiveMask" ) )
        expectedMask = step.at( "objectiveMask" ).get< uint8_t >();
      if( contentId == 9 && step.contains( "skipIf" ) )
      {
        if( !gateMatches( "RewardDoor", !solveScales ) )
          return failed( __LINE__ );
        if( solveScales )
        {
          if( !gateMatches( "ThePathtoRetribution", false ) )
            return failed( __LINE__ );
          continue;
        }
      }
      if( instance.getState() != InstanceContentState::DutyInProgress ||
          ( !guildhest && !instance.getEObjByName( "Exit" )->getPermissionInvisibility() ) )
        return failed( __LINE__ );
      if( step.contains( "objects" ) )
      {
        if( contentId == 15 && step.at( "objects" ).front() == "Unstablepaneling" )
          for( const auto* helper : { "unknown_15", "unknown_16" } )
            if( auto obj = instance.getEObjByName( helper ); obj && !obj->getPermissionInvisibility() )
              return failed( __LINE__ );
        if( contentId == 15 && step.value( "dropped", false ) &&
            !instance.getEObjByName( step.at( "objects" ).front().get< std::string >() ) )
          return failed( __LINE__ );
        if( contentId == 15 && step.at( "objects" ).front() == "Searchlightterminal" )
          for( const auto* pickup : { "Incendiary#37", "Incendiary#37_1", "Imperialidentificationkey_1", "Imperialidentificationkey" } )
            if( instance.getEObjByName( pickup ) )
              return failed( __LINE__ );
        if( contentId == 15 && step.at( "objects" ).front() == "Searchlightterminal_4" )
        {
          tick();
          for( uint32_t i = 0; i < 6; ++i )
            for( auto layout : { 4249645u + i, 4317265u + i } )
            {
              auto actor = instance.getActiveBNpcByLayoutId( layout );
              if( !actor || actor->getBNpcNameId() != ( i < 3 ? 297 : 2114 ) ||
                  !actor->hasFlag( Entity::Untargetable ) || !actor->hasFlag( Entity::Immobile ) )
                return failed( __LINE__ );
            }
          if( instance.getActiveBNpcByLayoutId( 4373183 ) || instance.getActiveBNpcByLayoutId( 4373184 ) )
            return failed( __LINE__ );
        }
        if( contentId == 15 && step.at( "objects" ).front() == "MarkXLIIIantiaircraftcannon" )
        {
          tick();
          for( uint32_t i = 0; i < 6; ++i )
            if( instance.getActiveBNpcByLayoutId( 4249645 + i ) || instance.getActiveBNpcByLayoutId( 4317265 + i ) )
              return failed( __LINE__ );
          for( auto layout : { 4373183u, 4373184u } )
          {
            auto guard = instance.getActiveBNpcByLayoutId( layout );
            if( !guard || guard->hasFlag( Entity::Untargetable ) || guard->getMaxHp() != 25835 )
              return failed( __LINE__ );
          }
          for( const auto& key : step.at( "objects" ).get< std::vector< std::string > >() )
            if( !walkToCastrum( key ) )
              return failed( __LINE__ );
          for( const auto& [ wall, marker ] : std::map< std::string, std::string >{
                 { "sgvf_w_lvd_b0118_1", "unknown_3" }, { "sgvf_w_lvd_b0250", "unknown_0" },
                 { "sgvf_w_lvd_b0118_2", "unknown_4" }, { "sgvf_w_lvd_b0118", "unknown_2" } } )
          {
            auto gate = instance.getEObjByName( wall );
            auto effect = instance.getEObjByName( marker );
            if( !gate || !effect || gate->getRot() != effect->getRot() ||
                Common::Util::distance( gate->getPos(), effect->getPos() ) > 0.01f ||
                gate->getCollisionData().size() != 1 || !gate->getCollisionData().front().m_useParentTransformation )
              return failed( __LINE__ );
          }
          for( const auto& [ key, layout ] : std::map< std::string, uint32_t >{
                 { "MarkXLIIIantiaircraftcannon", 4308645 }, { "MarkXLIIIantiaircraftcannon_1", 4308649 },
                 { "MarkXLIIIantiaircraftcannon_2", 4308651 } } )
          {
            auto gun = instance.getActiveBNpcByLayoutId( layout );
            if( !gun || gun->getBNpcBaseId() != 2244 || !gun->hasFlag( Entity::Untargetable ) ||
                Common::Util::distance( gun->getPos(), instance.getEObjByName( key )->getPos() ) > 1.f )
              return failed( __LINE__ );
          }
          auto craft = instance.getActiveBNpcByLayoutId( 4249660 );
          if( !craft || craft->getMaxHp() != 2778 || !craft->hasFlag( Entity::Untargetable ) )
            return failed( __LINE__ );
          const std::string gun = "MarkXLIIIantiaircraftcannon_1";
          pPlayer->setPos( instance.getEObjByName( gun )->getPos(), false );
          instance.pushActor( pPlayer );
          pPlayer->setLoadingComplete( true );
          const auto finishMovie = [&]() {
            auto& events = Common::Service< Manager::EventMgr >::ref();
            const auto director = instance.getDirectorId();
            auto event = pPlayer->getEvent( director );
            if( !event || !event->isCutscene() || !event->acceptsReturn( 3 ) )
              return false;
            // EventPlay consumes the scene arguments when serializing them.
            auto params = event->getScenePlayParams()->getParams( 3 );
            if( !params || !params->empty() )
              return false;
            events.handleReturnEventScene( *pPlayer, director, 3, 0, 1, { 0 } );
            events.checkEvent( *pPlayer, director );
            return !pPlayer->getEventCount();
          };
          tick();
          if( !finishMovie() )
            return failed( __LINE__ );
          dungeon.update( now += 3000 );
          if( pPlayer->getEventCount() )
            return failed( __LINE__ );
          auto mana = craft->getCurrentAction();
          if( !mana || mana->getId() != 679 || mana->getTargetId() != pPlayer->getId() )
            return failed( __LINE__ );
          use( gun, true );
          if( instance.getDirectorVar( 7 ) != 2 )
            return failed( __LINE__ );
          for( int shot = 0; shot < 6; ++shot )
          {
            if( !dungeon.isCurrentObjective( gun ) )
              return failed( __LINE__ );
            use( gun );
            if( instance.getDirectorVar( 7 ) != 2 )
              return failed( __LINE__ );
          }
          if( craft->getCurrentAction() )
            return failed( __LINE__ );
          pPlayer->setLoadingComplete( false );
          dungeon.update( now += 2999 );
          if( instance.getDirectorVar( 7 ) != 2 || pPlayer->getEventCount() )
            return failed( __LINE__ );
          dungeon.update( ++now );
          pPlayer->setLoadingComplete( true );
          tick();
          if( !finishMovie() )
            return failed( __LINE__ );
          tick();
          Logger::info( "Castrum formation, both door guards, ship approach and delayed impact scenes passed" );
          if( pPlayer->getEventCount() || !instance.getActiveBNpcByLayoutId( 4373183 ) ||
              !instance.getActiveBNpcByLayoutId( 4373184 ) )
            return failed( __LINE__ );
          pPlayer->setLoadingComplete( false );
          instance.removeActor( pPlayer );
          if( !instance.bindPlayer( pPlayer->getId() ) )
            return failed( __LINE__ );
          if( instance.getDirectorVar( 7 ) != 3 || instance.getActiveBNpcByLayoutId( 4249660 ) )
            return failed( __LINE__ );
          for( const auto& key : step.at( "objects" ).get< std::vector< std::string > >() )
            if( !instance.getEObjByName( key )->getPermissionInvisibility() || dungeon.isCurrentObjective( key ) )
              return failed( __LINE__ );
          continue;
        }
        const auto gates = step.value( "open", std::vector< std::string >{} );
        for( const auto& key : step.at( "objects" ).get< std::vector< std::string > >() )
        {
          if( contentId == 15 && key == "Searchlightterminal_3" )
          {
            use( key );
            if( !dungeon.isCurrentObjective( key ) )
              return failed( __LINE__ );
            for( int i = 0; i < 850; ++i )
              tick();
            auto cid = instance.getActiveBNpcByLayoutId( 4249164 );
            if( !cid || NpcSpawnPacket( *cid, *pPlayer ).data().Mount.Id != 14 ||
                instance.getActiveBNpcByLayoutId( 4249188 ) || instance.getEObjByName( "unknown_17" )->isCollisionEnabled() )
              return failed( __LINE__ );
          }
          if( contentId == 15 && key == "Imperialidentificationkey" )
          {
            for( int i = 0; i < 1250 && instance.getDirectorVar( 7 ) == 1; ++i )
              tick();
            if( instance.getDirectorVar( 7 ) != 2 || instance.getActiveBNpcByLayoutId( 4312520 ) )
              return failed( __LINE__ );
          }
          if( contentId == 15 && !walkToCastrum( key ) )
            return failed( __LINE__ );
          if( contentId == 15 && key != "Disposalchute" )
          {
            use( key, true );
            if( !dungeon.isCurrentObjective( key ) || instance.getEObjByName( key )->getPermissionInvisibility() )
              return failed( __LINE__ );
          }
          if( name == "castrumMeridianum" && key == "Incendiary#37" )
          {
            use( "Unstablepaneling" );
            if( dungeon.isCurrentObjective( "Unstablepaneling" ) ||
                !instance.getEObjByName( "Unstablepaneling" )->getPermissionInvisibility() ||
                instance.getDirectorVar( 6 ) )
              return failed( __LINE__ );
          }
          if( key == "Strongroomgate" &&
              ( !checkVigilTrap( { 25, 0, -112 }, { 4002759, 4002764, 4002766 } ) ||
                !checkVigilTrap( { 24, 0, -159 }, { 4002767, 4002769, 4240155 } ) ) )
            return failed( __LINE__ );
          if( key == "Strongroomgate" && ( !gateMatches( key, true ) || !splitPull( "Strongroom", 4000998, 4001006 ) ) )
            return failed( __LINE__ );
          if( name == "haukke" )
          {
            if( !instance.getEObjByName( key ) )
              return failed( __LINE__ );
            use( key, true );
            if( !dungeon.isCurrentObjective( key ) || !counterAndFlags( 1, manorFlags ) )
              return failed( __LINE__ );
          }
          if( name == "copperbell" && key == "Firesand" )
          {
            // The player walked past the Stonehauler and tried the plunger first.
            auto giant = instance.getEncounter( "Stonehauler" )->getBNpc( 4023421 );
            use( "Blastingdevice" );
            use( "Powderchamber" );
            if( !giant || !giant->isAlive() || !dungeon.isCurrentObjective( key ) ||
                !dungeon.isCurrentObjective( "Firesand_1" ) || !gateMatches( "unknown_14", true ) )
              return failed( __LINE__ );
          }
          if( name == "copperbell" && ( key == "Firesand_2" || key == "Firesand_3" ) )
          {
            const bool west = key == "Firesand_2";
            auto cap = instance.getEncounter( west ? "WestShaft" : "EastShaft" )->getBNpc( west ? 2790237 : 2790234 );
            if( !cap || instance.getEObjByName( key ) )
              return failed( __LINE__ );
            auto position = cap->getPos() + Common::Vector3{ 3.f, 0.f, 1.f };
            cap->setPos( position, false );
            cap->takeDamage( cap->getHp(), false );
            tick();
            auto drop = instance.getEObjByName( key );
            if( !drop || Common::Util::distance( position, drop->getPos() ) > 0.01f ||
                ( west && instance.getEObjByName( "Firesand_3" ) ) )
              return failed( __LINE__ );
          }
          if( name == "tamtara" )
            for( const auto& gate : gates )
              if( !gateMatches( gate, true ) )
                return failed( __LINE__ );
          if( instance.getEObjByName( key )->getPermissionInvisibility() )
          {
            Logger::error( "Unavailable dungeon objective {}", key );
            return failed( __LINE__ );
          }
          if( name == "totorak" )
          {
            if( key == "Magitekterminal" )
            {
              use( key );
              if( !gateMatches( "unknown_4", true ) || !counterAndFlags( 3, 0 ) )
                return failed( __LINE__ );
              use( "Magitekphotocell_3" );
              // The first terminal consumes four even when five are held.
              use( "Magitekphotocell_2" );
            }
            else
            {
              if( !gateMatches( "unknown_4", false ) || !counterAndFlags( 1, 1 ) )
                return failed( __LINE__ );
              instance.updateSpawnPoints();
              uint8_t cells = 1;
              for( const auto& [ layout, cell ] : std::map< uint32_t, std::string >{
                { 3908842, "Magitekphotocell_4" }, { 3910755, "Magitekphotocell_5" }, { 3921258, "Magitekphotocell_7" } } )
              {
                auto plant = instance.getActiveBNpcByLayoutId( layout );
                if( !plant || instance.getEObjByName( cell ) )
                  return failed( __LINE__ );
                plant->takeDamage( plant->getHp(), false );
                auto drop = instance.getEObjByName( cell );
                if( !drop || Common::Util::distance( drop->getPos(), plant->getPos() ) > 0.1f )
                  return failed( __LINE__ );
                use( cell );
                if( !counterAndFlags( ++cells, 1 ) )
                  return failed( __LINE__ );
              }
            }
            use( key, true );
            const bool firstTerminal = key == "Magitekterminal";
            if( !dungeon.isCurrentObjective( key ) || !counterAndFlags( firstTerminal ? 5 : 4, firstTerminal ? 0 : 1 ) )
              return failed( __LINE__ );
          }
          if( name == "tamtara" && key == "Cultistorb" && instance.getEObjByName( "Shortcut" )->getPermissionInvisibility() )
            return failed( __LINE__ );
          if( name == "tamtara" && key == "Cultistorb" )
          {
            use( key, true );
            if( !dungeon.isCurrentObjective( key ) || instance.getDirectorVar( 3 ) ||
                !gateMatches( "sgvf_w_lvd_b0118", true ) )
              return failed( __LINE__ );
          }
          if( key == "TheScalesofJudgment" && solveScales )
          {
            use( "Leftpan" );
            use( "Rightpan" );
          }
          if( name == "copperbell" )
          {
            if( key.find( "Sealedblastingdoor" ) == 0 &&
                ( !gateMatches( key, true ) || instance.getEObjByName( key )->getState() != 4 ) )
              return failed( __LINE__ );
            use( key, true );
            if( !dungeon.isCurrentObjective( key ) || instance.getEObjByName( key )->getPermissionInvisibility() )
              return failed( __LINE__ );
          }
          if( contentId == 13 && key.find( "Magitekterminal" ) == 0 )
          {
            if( key == "MagitekterminalVIII" && !splitPull( "LastHold", 4002652, 4002663 ) )
              return failed( __LINE__ );
            if( !holdPad( key ) || !gateMatches( gates.front(), key == step.at( "objects" ).front() ) )
              return failed( __LINE__ );
            if( key == "MagitekterminalIV" )
            {
              if( !gateMatches( "CellGate", true ) || !holdPad( "MagitekterminalI" ) ||
                  !gateMatches( "CellGate", false ) || !gateMatches( "Grandhallgate", false ) ||
                  !gateMatches( "GulletGate", false ) ||
                  instance.getEObjByName( "CellGate" )->getState() != eDoorState::Open ||
                  instance.getEObjByName( "Grandhallgate" )->getState() != eDoorState::Open )
                return failed( __LINE__ );
              Logger::info( "Darkhold split pulls, interrupted countdown, Grand Hall and optional cell passed" );
            }
          }
          else
            use( key );
          if( name == "brayflox" )
          {
            const auto flags = key == "RunstopHeadgate" ? 1 : key == "RunstopGutgate" ? 3 : 7;
            if( instance.getDirectorVar( 0 ) != flags || !gateMatches( key, false ) ||
                instance.getEObjByName( key )->getState() != eDoorState::Open )
              return failed( __LINE__ );
            if( key == "RunstopGutgate" )
            {
              instance.pushActor( pPlayer );
              struct Camp { uint32_t ally; Common::Vector3 pos; std::array< uint32_t, 3 > attackers; };
              const Camp camps[] = {
                { 4155136, { 81, 5, -79 }, { 3992769 } }, { 4000410, { 63, 3, -60 }, { 3977704, 3977705 } },
                { 4000412, { 40, 9, -144 }, { 3977696, 3977697, 3977698 } },
                { 4000414, { 17, 16, -64 }, { 3977699, 3977700, 3977701 } }
              };
              size_t expected = 1; // Pelican
              for( const auto& camp : camps )
              {
                pPlayer->setPos( camp.pos, false );
                tick();
                auto goblin = instance.getActiveBNpcByLayoutId( camp.ally );
                if( !goblin || goblin->getBNpcType() != Common::BNpcType::Friendly ||
                    dungeon.getCoffers( *pPlayer ).size() != expected )
                  return failed( __LINE__ );
                for( auto layout : camp.attackers )
                  if( layout )
                  {
                    auto mob = instance.getActiveBNpcByLayoutId( layout );
                    if( !mob || mob->hateListGetHighest() != goblin )
                      return failed( __LINE__ );
                    mob->takeDamage( mob->getHp(), false );
                  }
                tick();
                tick();
                ++expected;
                if( dungeon.getCoffers( *pPlayer ).size() != expected || instance.getDirectorVar( 0 ) != 3 )
                  return failed( __LINE__ );
              }
            }
          }
          if( name == "haukke" )
          {
            if( key == "Greenkey" )
              manorFlags = 1;
            else if( key == "Yellowkey" )
              manorFlags = 3;
            else if( key == "Bloodyparchment" )
              manorFlags = 7;
            if( !counterAndFlags( 1, manorFlags ) )
              return failed( __LINE__ );
            if( key == "IvyDoor" )
            {
              use( "Tinykey_3" );
              if( !counterAndFlags( 2, 1 ) )
                return failed( __LINE__ );
              use( "Lockeddoor_4" );
              if( !counterAndFlags( 1, 1 ) || !gateMatches( "Lockeddoor_4", false ) )
                return failed( __LINE__ );
            }
          }
          if( name == "copperbell" && key.find( "Firesand" ) == 0 )
          {
            ++firesand;
            use( key );
            if( instance.getDirectorVar( 2 ) != firesand || instance.getDirectorVar( 1 ) || firesand > 2 )
              return failed( __LINE__ );
          }
          if( name == "copperbell" && key.find( "Powderchamber" ) == 0 )
          {
            if( firesand != 2 || instance.getDirectorVar( 2 ) )
              return failed( __LINE__ );
            firesand = 0;
          }
          if( name == "copperbell" && key.find( "Tinykey" ) == 0 &&
              ( instance.getDirectorVar( 1 ) != 1 || instance.getDirectorVar( 2 ) ) )
            return failed( __LINE__ );
          if( name == "copperbell" && key.find( "Blastingdevice" ) == 0 )
          {
            const auto expected = key == "Blastingdevice" ? 1 : key == "Blastingdevice_1" ? 3 : 7;
            if( instance.getDirectorVar( 0 ) != expected || instance.getDirectorVar( 2 ) )
              return failed( __LINE__ );
            if( key == "Blastingdevice_2" )
            {
              // The party can reach the final room without pulling the Stonebreaker.
              auto giant = instance.getEncounter( "Stonebreaker" )->getBNpc( 4023560 );
              auto boss = instance.getEncounter( "Gyges" )->getBNpc( 2790304 );
              if( !giant || !giant->isAlive() || !boss || !boss->isAlive() ||
                  !gateMatches( "unknown_18", false ) || !gateMatches( "sgvf_w_lvd_b0118_2", false ) )
                return failed( __LINE__ );
              Logger::info( "Copperbell route to Gyges open with the Stonebreaker still alive" );
            }
          }
          if( name == "copperbell" && key == "Tinykey" )
          {
            auto guards = instance.getEncounter( "Gatekeepers" );
            auto last = guards->getBNpc( 4021732 );
            if( !last || !last->isAlive() || !dungeon.isCurrentObjective( "Sealedblastingdoor" ) )
              return failed( __LINE__ );
            last->takeDamage( last->getHp(), false );
            tick();
            if( guards->getStatus() != EncounterStatus::SUCCESS )
              return failed( __LINE__ );
            Logger::info( "Copperbell spriggan dropped the tiny key at death before the last coblyn" );
          }
          if( name == "copperbell" && key.find( "Sealedblastingdoor" ) == 0 &&
              ( instance.getDirectorVar( 1 ) || !gateMatches( key, false ) || instance.getEObjByName( key )->getState() != eDoorState::Open ) )
            return failed( __LINE__ );
          if( step.contains( "lift" ) )
          {
            const auto& lift = step.at( "lift" );
            const auto& upper = lift.at( "floors" ).at( 0 );
            const auto& lower = lift.at( "floors" ).at( 1 );
            auto car = instance.getEObjByName( lift.at( "platform" ) );
            auto top = instance.getEObjByName( upper.at( "gate" ) );
            auto bottom = instance.getEObjByName( lower.at( "gate" ) );
            auto controls = [ & ]( const auto& floor, bool docked, bool moving ) {
              auto gate = instance.getEObjByName( floor.at( "gate" ) );
              return gate->isCollisionEnabled() != docked && gate->getPermissionInvisibility() == ( docked ? 7 : 0 ) &&
                     ( !instance.getEObjByName( floor.at( "lever" ) )->getPermissionInvisibility() ) == docked &&
                     ( !instance.getEObjByName( floor.at( "call" ) )->getPermissionInvisibility() ) == !moving;
            };
            if( !controls( upper, false, true ) || !controls( lower, false, true ) )
              return failed( __LINE__ );
            if( car->getAnimation() != 2 || !top->isCollisionEnabled() || !bottom->isCollisionEnabled() ||
                !dungeon.isCurrentObjective( key ) )
              return failed( __LINE__ );
            now += 11000;
            tick();
            if( car->getAnimation() != 8 || !top->isCollisionEnabled() || bottom->isCollisionEnabled() ||
                dungeon.isCurrentObjective( key ) || std::abs( pPlayer->getPos().y - lower.at( "center" ).at( 1 ).get< float >() ) > 1.f )
              return failed( __LINE__ );
            const auto checkpoint = dungeon.getCheckpoint();
            if( !controls( upper, false, false ) || !controls( lower, true, false ) )
              return failed( __LINE__ );
            use( upper.at( "call" ) );
            if( car->getAnimation() != 1 || !bottom->isCollisionEnabled() )
              return failed( __LINE__ );
            now += 11000;
            tick();
            if( car->getAnimation() != 4 || !controls( upper, true, false ) || !controls( lower, false, false ) ||
                Common::Util::distance( pPlayer->getPos(), instance.getEObjByName( upper.at( "call" ) )->getPos() ) > 0.1f )
              return failed( __LINE__ );
            // Pulling the docked landing lever boards the player and deposits
            // them on the opposite landing, even if the cabin is inaccessible.
            use( upper.at( "call" ), true );
            if( car->getAnimation() != 4 )
              return failed( __LINE__ );
            use( upper.at( "call" ) );
            if( car->getAnimation() != 2 || Common::Util::distance( pPlayer->getPos(), top->getPos() ) > 6.f )
              return failed( __LINE__ );
            now += 11000;
            tick();
            if( car->getAnimation() != 8 || !checkpoint || !dungeon.getCheckpoint() ||
                !controls( lower, true, false ) ||
                Common::Util::distance( pPlayer->getPos(), instance.getEObjByName( lower.at( "call" ) )->getPos() ) > 3.5f ||
                Common::Util::distance( *checkpoint, *dungeon.getCheckpoint() ) > 0.f )
              return failed( __LINE__ );
            use( lower.at( "call" ) );
            now += 11000;
            tick();
            if( !controls( upper, true, false ) ||
                Common::Util::distance( pPlayer->getPos(), instance.getEObjByName( upper.at( "call" ) )->getPos() ) > 3.5f )
              return failed( __LINE__ );
            use( key );
            now += 11000;
            tick();
            Logger::info( "Copperbell {} cabin, landing switches, gate visibility and return trips passed", key );
          }
          if( name == "tamtara" )
          {
            // The five objective bytes captured in each 0x226 update.
            static const std::map< std::string, std::array< uint8_t, 5 > > progress = {
              { "Cultistorb", { 0x3c, 0, 0, 1, 0 } }, { "Cultistorb_1", { 0x38, 0, 0, 2, 1 } },
              { "Cultistrosary", { 0x38, 1, 0, 2, 3 } }, { "Sealedbarrier", { 0x38, 1, 1, 2, 3 } },
              { "Cultistorb_2", { 0x30, 1, 1, 3, 3 } }, { "Cultistorb_3", { 1, 1, 1, 4, 7 } }
            };
            const auto& expected = progress.at( key );
            for( uint8_t i = 0; i < expected.size(); ++i )
              if( instance.getDirectorVar( i ) != expected[ i ] )
                return failed( __LINE__ );
            if( instance.getEObjByName( key )->getPermissionInvisibility() != 7 )
              return failed( __LINE__ );
          }
          if( contentId == 15 && key == "Searchlightterminal_4" )
          {
            tick();
            if( instance.getDirectorVar( 9 ) != 1 || !dungeon.isCurrentObjective( "Searchlightterminal_5" ) ||
                instance.getActiveBNpcByLayoutId( 4373183 ) || instance.getActiveBNpcByLayoutId( 4373184 ) ||
                instance.getActiveBNpcByLayoutId( 4249660 ) )
              return failed( __LINE__ );
            for( uint32_t i = 0; i < 6; ++i )
              if( !instance.getActiveBNpcByLayoutId( 4249645 + i ) || !instance.getActiveBNpcByLayoutId( 4317265 + i ) )
                return failed( __LINE__ );
          }
          // Shifting sands stay usable for the rest of the party.
          const bool passage = step.contains( "destination" ) && step.at( "objects" ).size() == 1;
          const bool panel = contentId == 15 && key.find( "Unstablepaneling" ) == 0;
          if( panel )
          {
            const bool second = key == "Unstablepaneling_1";
            auto pump = instance.getEObjByName( second ? "unknown_12" : "unknown_9" );
            auto flow = instance.getEObjByName( second ? "unknown_11" : "unknown_10" );
            auto plate = instance.getEObjByName( key );
            if( !pump || !flow || plate->getState() != 6 || pump->getState() != 9 || dungeon.isCurrentObjective( key ) )
              return failed( __LINE__ );
            dungeon.update( now += 1499 );
            if( plate->getState() != 6 || pump->getState() != 9 )
              return failed( __LINE__ );
            dungeon.update( ++now );
            if( plate->getState() != 5 || pump->getState() != 8 || flow->getState() != 12 )
              return failed( __LINE__ );
          }
          if( ( instance.getEObjByName( key )->getPermissionInvisibility() == 0 ) != ( passage || panel ) )
          {
            Logger::error( "Unexpected visibility for dungeon objective {}", key );
            return failed( __LINE__ );
          }
          use( key );
        }
        if( name == "stoneVigil" && ( !gateMatches( "Strongroomgate", false ) || !dungeon.getCheckpoint() ||
                                      dungeon.getCheckpoint()->z != -217.f || instance.getDirectorVar( 0 ) != 3 ) )
          return failed( __LINE__ );
        if( name == "tamtara" )
          for( const auto& gate : gates )
            if( !gateMatches( gate, false ) )
              return failed( __LINE__ );
        continue;
      }

      const auto keys = step.contains( "encounters" ) ? step.at( "encounters" ).get< std::vector< std::string > >() : std::vector< std::string >{ step.at( "encounter" ).get< std::string >() };
      for( const auto& key : keys )
      {
        Logger::info( "Testing dungeon step {}", key );
        if( name == "brayflox" && key == "Aiatar" )
        {
          tick();
          if( instance.getDirectorVar( 0 ) != 7 )
            return failed( __LINE__ );
          pPlayer->setPos( { -66.f, 35.f, -235.f }, false );
          tick();
          if( instance.getDirectorVar( 0 ) != 15 )
            return failed( __LINE__ );
        }
        if( name == "totorak" && key == "Graffias" )
        {
          if( !counterAndFlags( 0, 3 ) || !gateMatches( "unknown_5", false ) || !dungeon.getCheckpoint() )
            return failed( __LINE__ );
          use( "Abacinationchamberdoor" );
          if( !counterAndFlags( 0, 7 ) || !gateMatches( "Abacinationchamberdoor", false ) )
            return failed( __LINE__ );
        }
        if( name == "tamtara" &&
            ( ( key == "RitualTwo" && !gateMatches( "sgvf_w_lvd_b0118", false ) ) ||
              ( key == "Rosary" && !gateMatches( "sgvf_w_lvd_b0118_1", false ) ) ||
              ( key == "RitualThree" && !gateMatches( "Sealedbarrier", false ) ) ||
              ( key == "Galvanth" && !gateMatches( "sgvf_w_lvd_b0118_5", false ) ) ) )
          return failed( __LINE__ );
        auto pFight = instance.getEncounter( key );
        auto def = EncounterDefinition::load( path + key );
        if( !pFight || pFight->getStatus() != EncounterStatus::IDLE )
          return failed( __LINE__ );
        if( World::dutyBossIntro( contentId, key, &step == &route.at( "steps" ).back() ).movie &&
            !testArenaIntro( instance, key, now ) )
          return failed( __LINE__ );
        if( name == "tamtara" && key.rfind( "Ritual", 0 ) == 0 &&
            ( !hasDeepcroftAction( def, 455, 430, 800, 33000 ) ||
              !hasDeepcroftAction( def, 455, 911, 10400, 33000 ) ||
              !hasDeepcroftAction( def, 455, 911, 19200, 33000 ) ||
              !hasDeepcroftAction( def, 455, 912, 22100, 24000 ) ) )
          return failed( __LINE__ );
        if( name == "tamtara" && key == "Galvanth" &&
            ( !hasDeepcroftAction( def, 73, 971, 900, 3200 ) ||
              !hasDeepcroftAction( def, 73, 988, 0, 26000, 80 ) ||
              !hasDeepcroftAction( def, 73, 987, 1000, 61500, 49 ) ) )
          return failed( __LINE__ );
        if( name == "amdaporKeepHard" && key == "RuinsGarden" )
        {
          auto passage = Common::Service< InstanceObjectCache >::ref().getGimmickRect( 189, 5031997 );
          if( !passage || instance.getDirectorVar( 0 ) != 1 || !dungeon.getCheckpoint() ||
              dungeon.getCoffers( *pPlayer ).size() != 1 || !gateMatches( "sgvf_f1d7_b0574", false ) )
            return failed( __LINE__ );
          pPlayer->setPos( { -94.5f, 3.f, 39.4f }, false );
          pPlayer->setConnected( true );
          pPlayer->setLoadingComplete( true );
          Common::Service< Scripting::ScriptMgr >::ref().onEnterEventRange( instance, *pPlayer, *passage );
          auto& tasks = Common::Service< Manager::TaskMgr >::ref();
          const auto start = Common::Util::getTimeMs();
          tasks.update( start );
          tasks.update( start + 1100 );
          if( !Common::Service< Manager::WarpMgr >::ref().finishWarp( *pPlayer ) ||
              Common::Util::distance( pPlayer->getPos(), *dungeon.getCheckpoint() ) > 0.1f )
            return failed( __LINE__ );
          pPlayer->setConnected( false );
          Logger::info( "Amdapor passage after Anchag reached the upper garden" );
        }
        if( key == "ChudoYudo" &&
            ( !checkVigilTrap( { 32, 8, 242 }, { 4240190 } ) ||
              !checkVigilTrap( { -24, 8, 168 }, { 4240192 } ) ) )
          return failed( __LINE__ );
        if( key == "Koshchei" &&
            ( !checkVigilTrap( { -24, 0, 48 }, { 4240197 } ) ||
              !checkVigilTrap( { -33, -1, 24 }, { 4240201 } ) ||
              !checkVigilTrap( { 24, 0, -4 }, { 4004499, 4005249, 4005250 } ) ) )
          return failed( __LINE__ );
        if( ( key == "ChudoYudo" && !splitPull( "Gatehouse", 4000945, 4000961 ) ) ||
            ( key == "Koshchei" && !splitPull( "Barracks", 4000975, 4000988 ) ) )
          return failed( __LINE__ );
        // Check the actual actors loaded by the script DLLs, including
        // multi-enemy rooms where only one actor gets the boss reward.
        for( const auto& actor : def.participants )
        {
          if( actor.timelineOnly )
            continue;
          if( contentId == 29 || contentId == 30 || contentId == 20013 || contentId == 20027 )
          {
            auto enemy = pFight->getBNpc( actor.layoutId );
            if( !enemy )
              return failed( __LINE__ );
            // Check the 3.3 spawn models, including mounted Odin.
            // A valid but unrelated base still spawns and can pass a clear test.
            const auto row = enemy->getBNpcNameId();
            const auto base = enemy->getBNpcBaseId();
            const auto expected = contentId == 29 ? row + ( row < 3272 ? 186 : 152 ) :
                                  contentId == 30 ? row + ( row < 3091 ? 461 : 439 ) :
                                  contentId == 20013 ? 2319u : 882u;
            const auto spawn = NpcSpawnPacket( *enemy, *pPlayer ).data();
            // Odin uses humanoid customization (BNpcBase 882, ModelChara 0) on Sleipnir.
            if( base != expected || ( contentId == 20027 ? ( spawn.Mount.Id != 42 || row != 887 ) : !spawn.ModelCharaId ) )
              return failed( __LINE__ );
          }
          auto exp = dungeonBossBaseExp( instance.getTerritoryTypeId(), actor.layoutId );
          if( !exp )
            continue;
          auto boss = pFight->getBNpc( actor.layoutId );
          if( !boss || monsterBaseExp( *boss ) != exp || exp <= dungeonMobExp(
              Common::Service< Data::ExdData >::ref(), instance.getTerritoryTypeId() ) )
            return failed( __LINE__ );
        }
        if( name == "haukke" && key == "Claviger" )
        {
          // Use the second pickup first. Keep one spare through the route to
          // detect checkpoints, wipes or completion overwriting the counter.
          use( "Lockeddoor" );
          use( "Tinykey_1", true );
          if( !gateMatches( "Lockeddoor", true ) || !counterAndFlags( 0, 0 ) )
            return failed( __LINE__ );
          use( "Tinykey_1" );
          use( "Tinykey_1" );
          use( "Lockeddoor", true );
          if( !gateMatches( "Lockeddoor", true ) || !counterAndFlags( 1, 0 ) )
            return failed( __LINE__ );
          use( "Lockeddoor" );
          use( "Lockeddoor_1" );
          if( !gateMatches( "Lockeddoor", false ) || !gateMatches( "Lockeddoor_1", true ) || !counterAndFlags( 0, 0 ) )
            return failed( __LINE__ );
          use( "Tinykey" );
          use( "Tinykey_2" );
          if( !counterAndFlags( 2, 0 ) )
            return failed( __LINE__ );
          use( "Lockeddoor_1" );
          use( "Lockeddoor_1" );
          if( !gateMatches( "Lockeddoor_1", false ) || !counterAndFlags( 1, 0 ) )
            return failed( __LINE__ );
        }
        if( name == "haukke" && key == "Claviger" )
        {
          auto boss = pFight->getBNpc( 3633770 );
          instance.updateSpawnPoints();
          for( auto layout : { 4090802, 3830293, 3829880, 3829865, 3847709, 3847703 } )
          {
            auto mob = instance.getActiveBNpcByLayoutId( layout );
            if( !mob || mob->getMaxHp() != ( layout == 4090802 ? 1264 : 2528 ) )
            {
              Logger::error( "Haukke layout {} has {} HP", layout, mob ? mob->getMaxHp() : 0 );
              return failed( __LINE__ );
            }
          }
          if( !boss || boss->getMaxHp() != 17904 )
            return failed( __LINE__ );
          auto victim = makeCombatTarget( boss );
          const auto aim = boss->getPos() + Common::Vector3{ 4.f, 0.f, 0.f };
          victim->setPos( aim, false );
          boss->addInRangeActor( victim );
          Action::Action fire( boss, 855, 0 );
          fire.setTargetId( victim->getId() );
          if( !fire.init( 115 ) || fire.getCastTime() != 3000 || !fire.isAreaAttack() ||
              Common::Util::distance( fire.getPos(), aim ) > 0.01f )
          {
            Logger::error( "Claviger 855 cast {} area {} offset {}", fire.getCastTime(), fire.isAreaAttack(),
                           Common::Util::distance( fire.getPos(), aim ) );
            return failed( __LINE__ );
          }
          boss->removeInRangeActor( *victim );
        }
        if( name == "haukke" && key == "Amandine" )
        {
          auto lady = pFight->getBNpc( 3632938 );
          pPlayer->setPos( lady->getPos(), false );
          pFight->onEnterRange( pPlayer );
          lady->aggro( pPlayer );
          tick();
          const auto pullStart = now;
          pFight->onLockout();
          if( !gateMatches( "LilyDoor", true ) )
            return failed( __LINE__ );
          lady->setHp( lady->getMaxHp() * 3 / 4 );
          tick();
          if( !dungeon.nearestLamp( pPlayer->getPos() ) )
            return failed( __LINE__ );
          for( auto layout : { 3760036, 3759943, 3759978, 3759975 } )
          {
            auto lamp = pFight->getBNpc( layout );
            if( !lamp || lamp->getMaxHp() != 746 || !lamp->hasFlag( Entity::Untargetable ) )
              return failed( __LINE__ );
          }
          use( "Voidlamp", true );
          if( instance.getEObjByName( "Voidlamp" )->getPermissionInvisibility() )
            return failed( __LINE__ );
          use( "Voidlamp" );
          if( !instance.getEObjByName( "Voidlamp" )->getPermissionInvisibility() )
            return failed( __LINE__ );
          // Leave three lamps lit. Relighting the fourth must not postpone
          // the other three or cause all four to hit at once.
          auto victim = makeCombatTarget( lady );
          victim->setPos( { -2, 17, 4 }, false );
          instance.pushActor( victim );
          auto pulse = [&]( uint64_t delta, uint32_t damage ) {
            victim->resetHp();
            const auto before = victim->getHp();
            dungeon.update( now += delta );
            if( victim->getHp() + damage == before )
              return true;
            Logger::error( "Lamp check +{}ms expected {}, HP {} -> {}", delta, damage, before, victim->getHp() );
            return false;
          };
          if( !pulse( 2999, 0 ) || !pulse( 1, 90 ) )
            return failed( __LINE__ );
          lady->setHp( lady->getMaxHp() / 2 );
          tick();
          if( instance.getEObjByName( "Voidlamp" )->getPermissionInvisibility() )
            return failed( __LINE__ );
          if( !pulse( 2999, 0 ) || !pulse( 1, 30 ) || !pulse( 6899, 0 ) || !pulse( 1, 90 ) )
            return failed( __LINE__ );
          // Keep the lamp test player in the territory so the combat scheduler sees the candle.
          victim->resetHp();
          pPlayer->setPos( lady->getPos(), false );
          // A slow burn can see both candles before the final trio.
          dungeon.update( now = pullStart + 39999 );
          if( pFight->getBNpc( 3632946 ) )
            return failed( __LINE__ );
          dungeon.update( ++now );
          auto candle = pFight->getBNpc( 3632946 );
          if( !candle || candle->getMaxHp() != 630 )
            return failed( __LINE__ );
          victim->addInRangeActor( candle );
          tick();
          dungeon.update( now += 17499 );
          if( candle->getCurrentAction() )
            return failed( __LINE__ );
          tick();
          auto explosion = candle->getCurrentAction();
          if( !explosion || explosion->getId() != 337 || explosion->isInterrupted() || explosion->getCastTime() != 3000 )
            return failed( __LINE__ );
          victim->removeInRangeActor( *candle );
          instance.removeActor( victim );
          dungeon.update( now = pullStart + 59999 );
          if( !pFight->getBNpc( 3632946 ) || pFight->getBNpc( 3632947 ) )
            return failed( __LINE__ );
          dungeon.update( ++now );
          if( !pFight->getBNpc( 3632947 ) || pFight->getBNpc( 3632945 ) )
            return failed( __LINE__ );
          lady->setHp( lady->getMaxHp() * 3 / 10 );
          tick();
          if( !pFight->getBNpc( 3632940 ) || !pFight->getBNpc( 3632944 ) || !pFight->getBNpc( 3632945 ) ||
              lady->getInvincibilityType() != Common::InvincibilityNone )
            return failed( __LINE__ );
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          if( pFight->getBNpc( 3632946 ) || pFight->getBNpc( 3632947 ) || pFight->getBNpc( 3760036 ) ||
              dungeon.nearestLamp( pPlayer->getPos() ) || pFight->getStatus() != EncounterStatus::IDLE ||
              !gateMatches( "LilyDoor", false ) || !counterAndFlags( 1, 7 ) )
            return failed( __LINE__ );
          Logger::info( "Haukke keys, parchment, lamp cancellation, relighting and wipe passed" );
        }
        if( contentId == 15 && key == "BlackEft" )
        {
          auto boss = pFight->getBNpc( 4248226 );
          if( !boss || NpcSpawnPacket( *boss, *pPlayer ).data().Mount.Id != 14 ||
              NpcSpawnPacket( *boss, *pPlayer ).data().Mode != static_cast< uint8_t >( Common::ActorStatus::Mounted ) )
            return failed( __LINE__ );
          pPlayer->setPos( boss->getPos(), false );
          pFight->onEnterRange( pPlayer );
          boss->aggro( pPlayer );
          tick();
          // getHpPercent truncates, so round the desired HP up to a whole point.
          auto atPercent = [&]( uint32_t percent ) {
            boss->setHp( ( boss->getMaxHp() * percent + 99 ) / 100 );
            tick();
          };
          atPercent( 56 );
          if( pFight->getBNpc( 4332706 ) || pFight->getBNpc( 4332707 ) || pFight->getBNpc( 4332708 ) )
            return failed( __LINE__ );
          atPercent( 55 );
          if( !pFight->getBNpc( 4332706 ) || !pFight->getBNpc( 4332707 ) || pFight->getBNpc( 4332708 ) )
            return failed( __LINE__ );
          atPercent( 26 );
          if( pFight->getBNpc( 4332708 ) )
            return failed( __LINE__ );
          atPercent( 25 );
          if( !pFight->getBNpc( 4332708 ) )
            return failed( __LINE__ );
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          if( pFight->getBNpc( 4332706 ) || pFight->getBNpc( 4332707 ) || pFight->getBNpc( 4332708 ) )
            return failed( __LINE__ );
          Logger::info( "Black Eft separate waves at 55% and 25% and wipe passed" );
        }
        if( contentId == 15 && key == "Vanguard" )
        {
          auto boss = pFight->getBNpc( 4248840 );
          if( !boss || pFight->getBNpc( 4328912 ) )
            return failed( __LINE__ );
          pPlayer->setPos( boss->getPos(), false );
          pFight->onEnterRange( pPlayer );
          boss->aggro( pPlayer );
          tick();
          auto atPercent = [&]( uint32_t percent ) {
            boss->setHp( ( boss->getMaxHp() * percent + 99 ) / 100 );
            tick();
          };
          atPercent( 26 );
          if( pFight->getBNpc( 4328912 ) )
            return failed( __LINE__ );
          atPercent( 25 );
          auto reinforcement = pFight->getBNpc( 4328912 );
          if( !reinforcement || reinforcement->getBNpcBaseId() != 2254 )
            return failed( __LINE__ );
          const auto spawn = NpcSpawnPacket( *reinforcement, *pPlayer ).data();
          if( spawn.NpcId != 2254 || spawn.NameId != 2092 || spawn.Mount.Id != 14 )
            return failed( __LINE__ );
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          if( pFight->getBNpc( 4328912 ) )
            return failed( __LINE__ );
          Logger::info( "Vanguard 25% reinforcement layout, mount and wipe passed" );
        }
        // A Secutor pursuing Cid must stay engaged while the party follows
        // from the breach to the searchlight, even before a player has hate.
        if( contentId == 15 && key == "Secutor" &&
            ( !pFight->isPositionInside( { 4.35f, 71.4f, -99.99f } ) ||
              !pFight->isPositionInside( { 22.32f, 76.36f, -143.68f } ) ||
              !pFight->isPositionInside( { 24.72f, 77.70f, -154.37f } ) ||
              !pFight->isPositionInside( { 7.28f, 70.2f, -66.71f } ) ||
              !pFight->isPositionInside( { 7.7f, 70.17f, -59.3f } ) ||
              pFight->isPositionInside( { 20.8f, 70.33f, 4.28f } ) ) )
          return failed( __LINE__ );
        if( contentId == 15 && key == "EastSupply" )
        {
          auto reaper = pFight->getBNpc( 4248518 );
          if( !reaper )
            return failed( __LINE__ );
          const auto spawn = NpcSpawnPacket( *reaper, *pPlayer ).data();
          if( spawn.Mount.Id != 14 || spawn.NameId != 2092 || spawn.NpcId != 2248 )
            return failed( __LINE__ );
          Logger::info( "Castrum reaper mount and identity passed" );
        }
        if( contentId == 15 && key == "MagitekArmor" )
        {
          if( !walkToCastrum( "Magitekmissile" ) || !walkToCastrum( "Magitekmissile_1" ) )
            return failed( __LINE__ );
          Logger::info( "Castrum navigation through both upper walkways and all objective gates passed" );
          for( int attempt = 0; attempt < 2; ++attempt )
          {
            auto armor = pFight->getBNpc( 4249676 );
            if( !armor || armor->getHp() != 23890 || armor->getBNpcBaseId() != 2027 )
              return failed( __LINE__ );
            const auto spawn = NpcSpawnPacket( *armor, *pPlayer ).data();
            if( spawn.Mount.Id != 16 || spawn.NpcId != 2027 || spawn.NameId != 2118 )
              return failed( __LINE__ );
            for( auto layout : { 4302686, 4302687, 4302689, 4302690 } )
            {
              auto gun = pFight->getBNpc( layout );
              if( !gun || gun->getMaxHp() != 1389 || !gun->hasFlag( Entity::PassiveObject ) || gun->hateListGetHighest() )
                return failed( __LINE__ );
            }
            pPlayer->setPos( armor->getPos(), false );
            pFight->onEnterRange( pPlayer );
            armor->aggro( pPlayer );
            tick();
            pFight->setStartTime( now );
            dungeon.update( now += 32000 );
            resolveActionResults( 1437 );
            if( armor->getHp() != 23890 )
              return failed( __LINE__ );
            for( auto layout : { 4302729, 4302731 } )
            {
              auto loader = pFight->getBNpc( layout );
              if( !loader || loader->getBNpcType() != Common::Friendly || loader->hateListGetHighest() )
                return failed( __LINE__ );
            }
            auto gun = pFight->getBNpc( 4302687 );
            use( "Magitekmissile", true );
            dungeon.update( now += 3000 );
            if( !gun->hasFlag( Entity::Untargetable ) )
              return failed( __LINE__ );
            use( "Magitekmissile" );
            dungeon.update( now += 2999 );
            if( !gun->hasFlag( Entity::Untargetable ) )
              return failed( __LINE__ );
            dungeon.update( ++now );
            tick();
            if( gun->hateListGetHighest() || gun->hasFlag( Entity::Untargetable ) ||
                dungeon.startCastrumGun( *pPlayer, gun->getId() ) )
              return failed( __LINE__ );
            pPlayer->setPos( gun->getPos(), false );
            if( !attempt )
            {
              instance.onTalk( *pPlayer, instance.getDirectorId(), gun->getId() );
              if( gun->hasFlag( Entity::Untargetable ) ||
                  dungeon.fireCastrumGun( *pPlayer, { 0, 0, 0 }, 1 ) ||
                  !dungeon.fireCastrumGun( *pPlayer, gun->getPos(), 2 ) )
                return failed( __LINE__ );
            }
            else
            {
              // A different party member can fire the first player's load.
              auto operatorPlayer = Entity::make_Player();
              operatorPlayer->setId( 0x1000000c );
              operatorPlayer->setTerritoryId( instance.getGuId() );
              operatorPlayer->setTerritoryTypeId( instance.getTerritoryTypeId() );
              operatorPlayer->setHp( 100 );
              operatorPlayer->setPos( gun->getPos(), false );
              if( !instance.bindPlayer( operatorPlayer->getId() ) )
                return failed( __LINE__ );
              instance.pushActor( operatorPlayer );
              operatorPlayer->setTargetId( gun->getId() );
              tick();
              if( gun->hasFlag( Entity::Untargetable ) ||
                  !dungeon.startCastrumGun( *operatorPlayer, gun->getId() ) ||
                  dungeon.fireCastrumGun( *pPlayer, armor->getPos(), 3 ) ||
                  !dungeon.fireCastrumGun( *operatorPlayer, armor->getPos(), 4 ) )
                return failed( __LINE__ );
              resolveActionResults( 1437 );
              instance.removeActor( operatorPlayer );
            }
            if( !gun->hasFlag( Entity::Untargetable ) || dungeon.fireCastrumGun( *pPlayer, armor->getPos(), 5 ) )
              return failed( __LINE__ );
            resolveActionResults( 1437 );
            if( armor->getHp() != ( attempt ? 20890 : 23890 ) )
              return failed( __LINE__ );
            use( "Magitekmissile_1" );
            tick();
            auto loader = pFight->getBNpc( 4302731 );
            if( !loader || Common::Util::distance( loader->getPos(), loader->getSpawnPos() ) < 0.01f )
              return failed( __LINE__ );
            if( !attempt )
            {
              dungeon.update( now += 2300 );
              auto nearGun = pFight->getBNpc( 4302689 );
              auto farGun = pFight->getBNpc( 4302686 );
              loader->takeDamage( loader->getHp(), false );
              tick();
              resolveActionResults( 1275 );
              if( nearGun->getHp() != 1257 || farGun->getHp() != 1389 )
                return failed( __LINE__ );
              dungeon.update( now += 14999 );
              if( !pFight->getBNpc( 4302689 )->hasFlag( Entity::Untargetable ) || loader->isAlive() )
                return failed( __LINE__ );
              dungeon.update( ++now );
              auto repaired = pFight->getBNpc( 4302731 );
              if( !repaired || !repaired->isAlive() || repaired == loader )
                return failed( __LINE__ );
            }
            pFight->setStatus( EncounterStatus::FAIL );
            tick();
          }
          Logger::info( "Castrum cannon timing, fixed damage and wipe passed" );
        }
        if( contentId == 14 && key == "Psycheflayer" )
        {
          auto boss = pFight->getBNpc( 3995259 );
          auto priest = pFight->getBNpc( 4270171 );
          if( !boss || !priest || !boss->hasFlag( Entity::Untargetable ) || !boss->hasFlag( Entity::Invisible ) ||
              priest->getHp() != 26668 || boss->getHp() != 55004 )
            return failed( __LINE__ );
          pPlayer->setPos( priest->getPos(), false );
          pFight->onEnterRange( pPlayer );
          priest->aggro( pPlayer );
          tick();
          if( !boss->hasFlag( Entity::Untargetable ) )
            return failed( __LINE__ );
          priest->takeDamage( priest->getHp(), false );
          tick();
          if( boss->hasFlag( Entity::Invisible | Entity::Untargetable ) || pFight->getStatus() == EncounterStatus::SUCCESS )
            return failed( __LINE__ );
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          boss = pFight->getBNpc( 3995259 );
          priest = pFight->getBNpc( 4270171 );
          if( !boss || !priest || !boss->hasFlag( Entity::Untargetable ) || priest->getHp() != 26668 )
            return failed( __LINE__ );
          Logger::info( "Amdapor priest burst kill, Psycheflayer reveal and wipe passed" );
        }
        if( contentId == 10 && key == "GiantBavarois" )
        {
          // A light party can kill the entire wave before its first elemental cast.
          // Keep the adds alive here to check each spell and the wipe cleanup.
          auto giant = pFight->getBNpc( 4084019 );
          if( !giant )
            return failed( __LINE__ );
          pPlayer->setPos( giant->getPos(), false );
          instance.pushActor( pPlayer );
          pFight->onEnterRange( pPlayer );
          giant->aggro( pPlayer );
          tick();
          if( pFight->getBNpc( 4084020 ) )
            return failed( __LINE__ );
          giant->setHp( giant->getMaxHp() * 85 / 100 );
          tick();
          const auto spawn = now;
          const std::map< uint32_t, uint32_t > spells{ { 4084020, 1395 }, { 4084021, 1397 }, { 4084023, 1396 } };
          for( const auto& [ layout, spell ] : spells )
          {
            auto add = pFight->getBNpc( layout );
            if( !add || add->getHp() != 1833 || add->getAutoAttackId() != 872 )
              return failed( __LINE__ );
            pPlayer->addInRangeActor( add );
            add->addInRangeActor( pPlayer );
          }
          std::set< uint32_t > seen;
          while( now - spawn < 12000 )
          {
            tick();
            for( const auto& [ layout, spell ] : spells )
            {
              auto add = pFight->getBNpc( layout );
              if( !add )
                return failed( __LINE__ );
              if( auto cast = add->getCurrentAction() )
              {
                if( now - spawn < 10500 || cast->getId() != spell || cast->getCastTime() != 1000 )
                  return failed( __LINE__ );
                seen.insert( layout );
              }
            }
          }
          if( seen.size() != spells.size() )
            return failed( __LINE__ );
          pFight->setStatus( EncounterStatus::FAIL );
          instance.removeActor( pPlayer );
          tick();
          for( const auto& [ layout, spell ] : spells )
            if( pFight->getBNpc( layout ) )
              return failed( __LINE__ );
          Logger::info( "Bavarois wave, Blizzard, Aero, Thunder and wipe passed" );
        }
        if( contentId == 15 && key == "Livia" )
        {
          auto livia = pFight->getBNpc( 4302710 );
          if( !livia || NpcSpawnPacket( *livia, *pPlayer ).data().Mount.Id != 0 )
            return failed( __LINE__ );
          auto marked = makeCombatTarget( livia );
          marked->setPos( livia->getPos(), false );
          marked->resetHp();
          livia->aggro( marked );
          livia->setHp( livia->getMaxHp() * 7 / 10 );
          tick();
          // The soldiers already have a different target when Livia calls the order.
          const uint32_t firstWave[] = { 4329200, 4329201, 4329205, 4329206 };
          for( auto layout : firstWave )
          {
            auto soldier = pFight->getBNpc( layout );
            if( !soldier || soldier->getMaxHp() != 2778 )
              return failed( __LINE__ );
            soldier->hateListUpdate( pPlayer, 5000 );
            soldier->updateAggroTarget();
            if( soldier->getTargetId() != pPlayer->getId() )
              return failed( __LINE__ );
          }
          instance.pushActor( marked );
          marked->addInRangeActor( livia );
          livia->addInRangeActor( marked );
          tick();
          for( auto layout : firstWave )
          {
            auto soldier = pFight->getBNpc( layout );
            if( soldier->getTargetId() != marked->getId() || soldier->hateListGetHighest() != marked ||
                soldier->hateListGetValue( marked ) != soldier->hateListGetValue( pPlayer ) + 1 )
              return failed( __LINE__ );
          }
          marked->removeInRangeActor( *livia );
          livia->removeInRangeActor( *marked );
          pFight->setStatus( EncounterStatus::FAIL );
          instance.removeActor( marked );
          tick();
          if( pFight->getBNpc( firstWave[ 0 ] ) )
            return failed( __LINE__ );
          Logger::info( "Livia redirected four soldiers and reset after wipe" );
        }
        if( contentId == 16 && key == "Ultima" )
        {
          for( int attempt = 0; attempt < 2; ++attempt )
          {
            auto boss = pFight->getBNpc( 4305689 );
            if( !boss || !boss->hasFlag( Entity::AutoAttackDisabled ) || !boss->hasStatusEffect( 350 ) ||
                std::abs( boss->getModifier( Common::ParamModifier::DamageTakenPercent ) - 0.01f ) > 0.001f )
              return failed( __LINE__ );
            pPlayer->setPos( boss->getPos(), false );
            pFight->onEnterRange( pPlayer );
            boss->aggro( pPlayer );
            tick();
            pFight->setStartTime( now );
            dungeon.update( now += 36999 );
            if( !boss->hasFlag( Entity::AutoAttackDisabled ) || !boss->hasStatusEffect( 350 ) )
              return failed( __LINE__ );
            dungeon.update( ++now );
            if( boss->hasFlag( Entity::AutoAttackDisabled ) || boss->hasStatusEffect( 350 ) ||
                boss->getModifier( Common::ParamModifier::DamageTakenPercent ) != 1.f )
              return failed( __LINE__ );
            pFight->setStatus( EncounterStatus::FAIL );
            tick();
          }
          Logger::info( "Ultima ward and auto-attack release at 37s on pull and retry passed" );
        }
        if( contentId == 16 && key == "Lahabrea" )
        {
          auto boss = pFight->getBNpc( 4305720 );
          if( !boss || pFight->getBNpc( 4335326 ) || pFight->getBNpc( 4331588 ) )
            return failed( __LINE__ );
          std::vector< Entity::PlayerPtr > party;
          for( int i = 0; i < 3; ++i )
          {
            auto victim = makeCombatTarget( boss );
            victim->setId( 0x10000010 + i );
            victim->setPos( boss->getPos() + Common::Vector3{ 0, 0, ( i - 1 ) * 9.f }, false );
            victim->resetHp();
            instance.pushActor( victim );
            boss->aggro( victim );
            party.push_back( victim );
          }
          tick();
          auto pitch = pFight->getBNpc( 4331588 );
          auto light = pFight->getBNpc( 4335326 );
          if( !pitch || !light || light->getBNpcBaseId() != 2234 )
            return failed( __LINE__ );
          // Only the two helpers are in the test range scan. Spread the party
          // beyond the circle diameter to distinguish three hits from a stack.
          for( auto& victim : party )
          {
            victim->addInRangeActor( pitch );
            pitch->addInRangeActor( victim );
            victim->addInRangeActor( light );
          }
          tick();
          const auto before = instance.getNextActionResultId();
          dungeon.update( now += 3000 );
          if( instance.getNextActionResultId() != before + 2 )
            return failed( __LINE__ );
          dungeon.update( now += 24800 );
          resolveActionResults( 1391 );
          for( auto& victim : party )
            if( victim->getHp() != victim->getMaxHp() )
              return failed( __LINE__ );
          dungeon.update( now += 200 );
          resolveActionResults( 1391 );
          for( auto& victim : party )
          {
            if( victim->getHp() >= victim->getMaxHp() )
              return failed( __LINE__ );
            victim->removeInRangeActor( *pitch );
            pitch->removeInRangeActor( *victim );
            victim->removeInRangeActor( *light );
          }
          pFight->setStatus( EncounterStatus::FAIL );
          for( auto& victim : party )
            instance.removeActor( victim );
          tick();
          if( pFight->getBNpc( 4335326 ) || pFight->getBNpc( 4331588 ) )
            return failed( __LINE__ );
          Logger::info( "Lahabrea opening blessing, three separate pitch circles and reset passed" );
        }
        if( contentId == 13 && key == "Taulurd" && !splitPull( "Deepvoid", 4002230, 4321741 ) )
          return failed( __LINE__ );
        if( contentId == 13 && key == "AllSeeingEye" )
        {
          tick();
          auto boss = pFight->getBNpc( 70001301 );
          if( !boss || boss->getMaxHp() != 40850 || instance.getActiveBNpcByLayoutId( 4000401 ) ||
              !boss->hasStatusEffect( 325 ) || boss->hasStatusEffectByFlag( Common::StatusEffectFlag::LockMovement ) ||
              boss->hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) )
            return failed( __LINE__ );
          auto glowing = [&]( unsigned active ) {
            for( unsigned i = 3; i <= 6; ++i )
            {
              auto light = instance.getEObjByName( "sgvf_r1r1_b0173_" + std::to_string( i ) );
              if( light->getAnimation() != ( i == active ? 5 : 6 ) ||
                  ( light->getPermissionInvisibility() == 0 ) != ( i == active ) )
                return false;
            }
            return true;
          };
          pPlayer->setPos( boss->getPos(), false );
          pFight->onEnterRange( pPlayer );
          boss->aggro( pPlayer );
          tick();
          tick();
          if( !glowing( 3 ) || !dungeon.partyDestination() )
            return failed( __LINE__ );
          const auto pull = now;
          const auto first = *dungeon.partyDestination();
          pPlayer->setPos( first, false );
          tick();
          const auto hp = boss->getHp();
          boss->takeDamage( 10, false );
          if( !pPlayer->hasStatusEffect( 322 ) || boss->getHp() != hp ||
              pPlayer->hasStatusEffectByFlag( Common::StatusEffectFlag::LockMovement ) ||
              pPlayer->hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) )
            return failed( __LINE__ );
          boss->setPos( first, false );
          tick();
          boss->takeDamage( 10, false );
          if( boss->hasStatusEffect( 325 ) || boss->getHp() != hp - 10 )
            return failed( __LINE__ );
          boss->setHp( hp / 4 );
          now = pull + 56000;
          tick();
          if( !glowing( 3 ) || !pPlayer->hasStatusEffect( 322 ) )
            return failed( __LINE__ );
          now = pull + 68000;
          for( unsigned i : { 4u, 5u, 6u, 3u } )
          {
            tick();
            if( !glowing( i ) || !dungeon.partyDestination() || !boss->hasStatusEffect( 325 ) ||
                pPlayer->hasStatusEffect( 322 ) || !pFight->isPositionInside( *dungeon.partyDestination() ) )
              return failed( __LINE__ );
            pPlayer->setPos( *dungeon.partyDestination(), false );
            boss->setPos( *dungeon.partyDestination(), false );
            tick();
            if( !pPlayer->hasStatusEffect( 322 ) || boss->hasStatusEffect( 325 ) )
              return failed( __LINE__ );
            now += 62000;
          }
          tick();
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          tick();
          auto reset = pFight->getBNpc( 70001301 );
          if( !reset || reset == boss || !glowing( 3 ) || dungeon.partyDestination() || !reset->hasStatusEffect( 325 ) )
            return failed( __LINE__ );
          reset->setHp( 0 );
          tick();
          pPlayer->setPos( instance.getEObjByName( "sgvf_r1r1_b0173_6" )->getPos(), false );
          tick();
          if( pFight->getStatus() != EncounterStatus::SUCCESS || !pPlayer->hasStatusEffect( 322 ) ||
              instance.getActiveBNpcByLayoutId( 4000401 ) || dungeon.partyDestination() )
            return failed( __LINE__ );
          for( unsigned i = 3; i <= 6; ++i )
            if( instance.getEObjByName( "sgvf_r1r1_b0173_" + std::to_string( i ) )->getAnimation() != 5 )
              return failed( __LINE__ );
          pPlayer->setPos( pFight->getPos(), false );
          tick();
          if( pPlayer->hasStatusEffect( 322 ) )
            return failed( __LINE__ );
          Logger::info( "Dzemael Eye patrol, 101/1001 damage, Crystal Veil, timed lights and wipe passed" );
          continue;
        }
        if( contentId == 20 && key == "GobmachineGVi" )
        {
          SimulationClock::Scope clock( now );
          auto boss = pFight->getBNpc( 4599073 );
          if( !boss || boss->getMaxHp() != 52948 )
            return failed( __LINE__ );
          auto tank = makeCombatTarget( boss );
          tank->setLevel( 50 );
          equipAdventurer( *tank, {} );
          auto center = pFight->getArenaCenter();
          tank->setPos( center + Common::Vector3{ 2.f, 0.f, 0.f }, false );
          instance.pushActor( tank );
          tank->resetHp();
          pFight->onEnterRange( tank );
          boss->addInRangeActor( tank );
          tank->addInRangeActor( boss );
          boss->aggro( tank );
          auto advance = [ & ] {
            clock.advance( 100 );
            boss->processActions();
            tick();
            Common::Service< Manager::TaskMgr >::ref().update( now );
          };
          boss->setHp( 44000 );
          for( unsigned i = 0; i < 40; ++i )
            advance();
          if( boss->hasStatusEffect( 481 ) )
            return failed( __LINE__ );
          boss->setHp( 41000 );
          for( unsigned i = 0; i < 40 && !boss->hasStatusEffect( 481 ); ++i )
            advance();
          if( !boss->hasStatusEffect( 481 ) || boss->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
            return failed( __LINE__ );
          for( unsigned i = 0; i < 250; ++i )
            advance();
          std::vector< Entity::BNpcPtr > carpet;
          for( const auto& [ id, mob ] : instance.getBNpcs() )
            if( mob->getLayoutId() == 4621582 )
              carpet.push_back( mob );
          if( carpet.size() != 18 || !pFight->getBNpc( 4621581 ) )
            return failed( __LINE__ );
          auto bomb = carpet.front();
          tank->addInRangeActor( bomb );
          bomb->addInRangeActor( tank );
          const auto start = bomb->getPos();
          // Strike toward the center so the test stays on the walkable floor.
          tank->setPos( start + ( start - center ) * 0.15f, false );
          Action::ActionResult strike( tank, bomb );
          strike.damage( 100, Common::TypeDamageHp, 1 );
          strike.execute();
          if( bomb->getHp() != 5456 || Common::Util::distance( start, bomb->getPos() ) < 2.f )
            return failed( __LINE__ );
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          instance.removeActor( tank );
          for( const auto& [ id, mob ] : instance.getBNpcs() )
            if( mob->getLayoutId() == 4621582 || mob->getLayoutId() == 4621581 )
              return failed( __LINE__ );
          auto fresh = pFight->getBNpc( 4599073 );
          if( !fresh || fresh == boss || fresh->hasStatusEffect( 481 ) || fresh->getHp() != 52948 )
            return failed( __LINE__ );
          fresh->setHp( 0 );
          tick();
          if( pFight->getStatus() != EncounterStatus::SUCCESS )
            return failed( __LINE__ );
          Logger::info( "Gobmachine threshold, carpet knockback and mid-phase reset passed" );
          continue;
        }
        if( contentId == 19 && key == "Halicarnassus" )
        {
          SimulationClock::Scope clock( now );
          // Keep the party off the add to exercise all three rain strengths.
          for( const auto [ hp, rain ] : { std::pair{ 1u, 1720u }, { 3200u, 1721u }, { 8611u, 1722u } } )
          {
            auto boss = pFight->getBNpc( 4509150 );
            if( !boss || boss->getMaxHp() != 88896 || pFight->getBNpc( 4509154 ) )
              return failed( __LINE__ );
            auto tank = makeCombatTarget( boss );
            tank->setLevel( 50 );
            equipAdventurer( *tank, {} );
            tank->setPos( boss->getPos() + Common::Vector3{ 3.f, 0.f, 0.f }, false );
            instance.pushActor( tank );
            tank->resetHp();
            pFight->onEnterRange( tank );
            boss->addInRangeActor( tank );
            tank->addInRangeActor( boss );
            boss->aggro( tank );
            boss->setHp( 65000 );
            bool stoneskinCast = false;
            auto advance = [ & ] {
              clock.advance( 100 );
              tank->resetHp();
              boss->processActions();
              if( auto add = pFight->getBNpc( 4509154 ) )
              {
                add->update( now );
                if( auto cast = add->getCurrentAction(); cast && cast->getId() == 1008 )
                  stoneskinCast = cast->getTargetId() == boss->getId();
              }
              tick();
              Common::Service< Manager::TaskMgr >::ref().update( now );
            };
            for( int i = 0; i < 20 && !pFight->getBNpc( 4509154 ); ++i )
              advance();
            auto add = pFight->getBNpc( 4509154 );
            if( !add || add->getMaxHp() != 8611 || boss->getInvincibilityType() != Common::InvincibilityStayAlive )
              return failed( __LINE__ );
            tank->addInRangeActor( add );
            add->addInRangeActor( tank );
            boss->addInRangeActor( add );
            add->addInRangeActor( boss );
            add->setHp( hp );
            for( int i = 0; i < 145; ++i )
            {
              if( auto cast = boss->getCurrentAction(); cast && cast->getId() == 1762 )
                break;
              advance();
            }
            if( hp > 1 && !stoneskinCast )
              return failed( __LINE__ );
            if( hp > 1 && ( !boss->hasStatusEffect( 151 ) || add->hasStatusEffect( 151 ) ) )
              return failed( __LINE__ );
            if( !boss->getCurrentAction() || boss->getCurrentAction()->getId() != 1762 )
              return failed( __LINE__ );
            for( int i = 1; i <= 60; ++i )
            {
              advance();
              if( boss->getHp() != 65000 + ( i >= 40 ? hp : 0 ) ||
                  ( i < 60 && add->hasFlag( Entity::Untargetable ) != ( i >= 40 ) ) )
                return failed( __LINE__ );
            }
            if( pFight->getBNpc( 4509154 ) || !boss->getCurrentAction() || boss->getCurrentAction()->getId() != rain )
              return failed( __LINE__ );
            // The next mandatory wave still holds the boss above zero.
            advance();
            if( boss->getInvincibilityType() != Common::InvincibilityStayAlive )
              return failed( __LINE__ );
            pFight->setStatus( EncounterStatus::FAIL );
            tick();
            instance.removeActor( tank );
          }
          pFight->getBNpc( 4509150 )->setHp( 0 );
          tick();
          if( pFight->getStatus() != EncounterStatus::SUCCESS )
            return failed( __LINE__ );
          Logger::info( "Halicarnassus sacrifice HP, 4s heal, 6s rain tiers and reset passed" );
          continue;
        }
        if( contentId == 12 && ( key == "Princess" || key == "Chimera" ) )
        {
          SimulationClock::Scope clock( now );
          const bool ants = key == "Princess";
          const auto layout = ants ? 4272307u : 4090098u;
          const auto helper = ants ? 4272313u : 4272333u;
          auto boss = pFight->getBNpc( layout );
          if( !boss || boss->getMaxHp() != ( ants ? 21700 : 49600 ) )
            return failed( __LINE__ );
          auto tank = makeCombatTarget( boss );
          tank->setLevel( 38 );
          equipAdventurer( *tank, {} );
          tank->setPos( boss->getPos() + Common::Vector3{ 3.f, 0.f, 0.f }, false );
          instance.pushActor( tank );
          tank->resetHp();
          pFight->onEnterRange( tank );
          boss->addInRangeActor( tank );
          tank->addInRangeActor( boss );
          boss->aggro( tank );
          auto advance = [ & ] {
            clock.advance( 100 );
            boss->processActions();
            if( auto add = pFight->getBNpc( helper ) )
            {
              if( !tank->isInRangeSet( add ) )
              {
                tank->addInRangeActor( add );
                add->addInRangeActor( tank );
              }
              add->processActions();
            }
            tick();
            Common::Service< Manager::TaskMgr >::ref().update( now );
          };
          const unsigned threshold = ants ? 33 : 61;
          boss->setHp( boss->getMaxHp() * ( threshold + 1 ) / 100 );
          for( int i = 0; i < 10; ++i )
            advance();
          if( pFight->getBNpc( helper ) )
            return failed( __LINE__ );
          boss->setHp( boss->getMaxHp() * threshold / 100 );
          for( int i = 0; i < 20 && !pFight->getBNpc( helper ); ++i )
            advance();
          auto add = pFight->getBNpc( helper );
          if( !add || add->getMaxHp() != ( ants ? 2480 : 1550 ) )
            return failed( __LINE__ );
          if( ants )
          {
            // Let the Marshal complete Formic Pheromones without party focus fire.
            bool pheromones = false;
            for( int i = 0; i < 300 && !pFight->hasLivingSpawn( 4272315 ); ++i )
            {
              tank->resetHp();
              advance();
              if( auto cast = add->getCurrentAction() )
                pheromones |= cast->getId() == 1110;
            }
            unsigned soldiers = 0;
            for( const auto& [ id, mob ] : instance.getBNpcs() )
              if( mob->isAlive() && mob->getBNpcBaseId() == 1609 && mob->getMaxHp() == 232 &&
                  pFight->isPriorityTarget( *mob ) )
                ++soldiers;
            auto guard = pFight->getBNpc( 4272314 );
            if( !pheromones || soldiers != 3 || !guard || !pFight->isPriorityTarget( *guard ) )
              return failed( __LINE__ );
          }
          else
          {
            if( !add->hasFlag( Entity::Untargetable ) )
              return failed( __LINE__ );
            for( int i = 0; i < 119; ++i )
              advance();
            if( Common::Util::distance( add->getPos(), tank->getPos() ) > 1.f || tank->hasStatusEffect( 17 ) )
              return failed( __LINE__ );
            // Chorus resolves at 12s plus the normal action result delay.
            for( int i = 0; i < 6; ++i )
              advance();
            auto paralysis = tank->getStatusEffectById( 17 );
            if( !paralysis || paralysis->getDuration() != 30000 )
              return failed( __LINE__ );
            for( int i = 0; i < 21; ++i )
              advance();
            if( pFight->getBNpc( helper ) )
              return failed( __LINE__ );
          }
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          if( pFight->getBNpc( helper ) || pFight->hasLivingSpawn( 4272315 ) || pFight->getBNpc( layout ) == boss )
            return failed( __LINE__ );
          instance.removeActor( tank );
          pFight->getBNpc( layout )->setHp( 0 );
          tick();
          if( pFight->getStatus() != EncounterStatus::SUCCESS )
            return failed( __LINE__ );
          Logger::info( "{} summon timing and reset passed", key );
          continue;
        }
        if( contentId == 12 && key == "GiantTunnelWorm" )
        {
          SimulationClock::Scope clock( now );
          auto boss = pFight->getBNpc( 4090078 );
          auto pillar = pFight->getBNpc( 4272320 );
          auto desert = pFight->getBNpc( 4272319 );
          if( !boss || boss->getMaxHp() != 32550 || !pillar || !desert || pillar->getBNpcBaseId() != 1611 || desert->getBNpcBaseId() != 1610 ||
              pillar->getMaxHp() != 1550 || desert->getMaxHp() != 1550 || !pillar->hasFlag( Entity::Untargetable ) ||
              !desert->hasFlag( Entity::Untargetable ) )
            return failed( __LINE__ );
          const auto center = boss->getSpawnPos();
          auto tank = makeCombatTarget( boss );
          tank->setClassJob( Common::ClassJob::Marauder );
          tank->setLevel( 40 );
          equipAdventurer( *tank, {} );
          tank->setPos( center + Common::Vector3{ 8.f, 0.f, 0.f }, false );
          instance.pushActor( tank );
          tank->resetHp();
          pFight->onEnterRange( tank );
          for( const auto& actor : { boss, pillar, desert } )
            actor->addInRangeActor( tank );
          boss->aggro( tank );
          auto advance = [ & ] {
            clock.advance( 100 );
            boss->processActions();
            tick();
            Common::Service< Manager::TaskMgr >::ref().update( now );
          };
          auto dive = [ & ]( uint64_t delay = 30000 ) {
            tank->resetHp();
            const auto start = now;
            while( now < start + 35000 && !boss->hasFlag( Entity::Untargetable ) )
              advance();
            const auto hp = boss->getHp();
            boss->takeDamage( 1, false );
            return now >= start + delay && now <= start + delay + 2000 && boss->getHp() == hp && boss->hasFlag( Entity::Untargetable ) &&
                   boss->hasFlag( Entity::AutoAttackDisabled ) && boss->getAgentId() == -1;
          };
          if( !dive( 27200 ) || !tank->hasStatusEffect( 270 ) )
            return failed( __LINE__ );
          tank->resetHp();
          const auto start = now;
          unsigned hits = 0, steps = 0;
          float last = center.x - 24.f;
          while( now < start + 11400 )
          {
            const auto before = tank->getHp();
            advance();
            if( dungeon.earthbreak().has_value() != ( now >= start + 8500 ) )
              return failed( __LINE__ );
            if( dungeon.sandPillar() && before > tank->getHp() )
              ++hits;
            if( const auto& point = dungeon.sandPillar(); point && point->x != last )
            {
              if( now != start + 8000 + 500 * steps || std::abs( point->z - center.z ) > 1.f || point->x <= last ||
                  Common::Util::distance( boss->getPos(), *point ) > 0.1f )
                return failed( __LINE__ );
              last = point->x;
              ++steps;
              // Step onto the middle of the locked lane after it starts.
              if( steps == 1 )
                tank->setPos( center, false );
            }
          }
          Logger::info( "Sand Pillar pass, {} points, hit count {}", steps, hits );
          // The old simulated dodge stopped at 12 yalms, inside Earthbreak.
          if( !dungeon.earthbreak() )
            return failed( __LINE__ );
          tank->setPos( *dungeon.earthbreak() + Common::Vector3{ 12.f, 0.f, 0.f }, false );
          tank->resetHp();
          advance(); // Earthbreak 500 ms after the seventh pulse.
          if( steps != 7 || hits != 1 || dungeon.earthbreak() || dungeon.sandPillar() )
            return failed( __LINE__ );
          for( int i = 0; i < 10; ++i )
            advance();
          if( tank->getHp() >= tank->getMaxHp() || dungeon.earthbreak() || boss->hasFlag( Entity::Immobile ) ||
              boss->hasFlag( Entity::Untargetable ) || boss->getInvincibilityType() != Common::InvincibilityNone )
            return failed( __LINE__ );

          const auto edge = center + Common::Vector3{ 18.f, 0.f, 0.f };
          tank->setPos( edge, false );
          if( !dive( 32000 ) )
            return failed( __LINE__ );
          tank->resetHp();
          for( int i = 0; i < 75; ++i )
          {
            advance();
            if( dungeon.sandPillar() )
              return failed( __LINE__ );
          }
          Logger::info( "Bottomless Desert pull to {} yalms, HP {}/{}",
                        Common::Util::distance( center, tank->getPos() ), tank->getHp(), tank->getMaxHp() );
          const auto nav = instance.getNaviProvider();
          if( !nav || !nav->hasNaviMesh() )
            return failed( __LINE__ );
          const auto pulled = tank->getPos();
          const auto floor = nav->findNearestPosition( pulled.x, pulled.y, pulled.z );
          if( !dungeon.earthbreak() || Common::Util::distance( *dungeon.earthbreak(), center ) > 0.1f ||
              Common::Util::distance( center, pulled ) > 3.f || Common::Util::distance( pulled, floor ) > 0.3f ||
              tank->getHp() >= tank->getMaxHp() )
            return failed( __LINE__ );
          tank->setPos( center + Common::Vector3{ 15.5f, 0.f, 0.f }, false );
          const auto safeHp = tank->getHp();
          for( int i = 0; i < 45; ++i )
          {
            advance();
            if( dungeon.earthbreak().has_value() != ( i < 34 ) )
              return failed( __LINE__ );
          }
          if( tank->getHp() != safeHp || dungeon.earthbreak() || boss->hasFlag( Entity::Untargetable ) ||
              Common::Util::distance( boss->getPos(), center ) > 0.1f || !dive() )
            return failed( __LINE__ );
          for( int i = 0; i < 85; ++i )
            advance();
          if( !dungeon.sandPillar() )
            return failed( __LINE__ );
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          if( dungeon.sandPillar() || dungeon.earthbreak() || pFight->getBNpc( 4090078 ) == boss ||
              pFight->getBNpc( 4090078 )->hasFlag( Entity::Untargetable ) )
            return failed( __LINE__ );
          instance.removeActor( tank );
          pFight->getBNpc( 4090078 )->setHp( 0 );
          tick();
          if( pFight->getStatus() != EncounterStatus::SUCCESS )
            return failed( __LINE__ );
          Logger::info( "Tunnel worm dive, Sand Pillar, pull, Earthbreak, recovery and underground reset passed" );
          continue;
        }
        if( contentId == 11 && key == "Isgebind" )
        {
          SimulationClock::Scope clock( now );
          const bool loaded = pPlayer->isLoadingComplete();
          pPlayer->setLoadingComplete( true );
          auto boss = pFight->getBNpc( 4001014 );
          auto helper = pFight->getBNpc( 4270034 );
          if( !helper || helper->getSubActorCount() != 4 || helper->getBNpcBaseId() != 434 )
            return failed( __LINE__ );
          std::set< uint32_t > ids;
          for( const auto& sheet : helper->getSubActors() )
            if( !sheet.actorId || !ids.insert( sheet.actorId ).second )
              return failed( __LINE__ );

          const auto center = pFight->getPos();
          pPlayer->setPos( center, false );
          pPlayer->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          if( !instance.getPlayer( pPlayer->getId() ) )
            instance.pushActor( pPlayer );
          else
            instance.updateActorPosition( *pPlayer );
          pFight->onEnterRange( pPlayer );
          boss->addInRangeActor( pPlayer );
          helper->addInRangeActor( pPlayer );
          boss->aggro( pPlayer );
          auto advance = [ & ] {
            clock.advance( 100 );
            boss->processActions();
            helper->update( now + 100 );
            tick();
          };
          auto& actions = Common::Service< Manager::ActionMgr >::ref();
          if( !actions.handleTargetedAction( *boss, 1023, pPlayer->getId(), 0, 165 ) )
            return failed( __LINE__ );
          for( int i = 0; i < 25; ++i )
            advance();
          if( !dungeon.icePools().empty() )
            return failed( __LINE__ );
          advance();
          if( dungeon.icePools().size() != 1 || !pPlayer->hasStatusEffect( 268 ) )
            return failed( __LINE__ );
          const auto ground = dungeon.icePools().front();
          const auto visual = ground.actor->getId();
          if( ground.expires != now + 30000 || pPlayer->hasStatusEffect( 487 ) || !ground.actor->isArea() )
            return failed( __LINE__ );
          if( !pPlayer->hasSpawnedActor( visual ) )
            return failed( __LINE__ );
          // A returning viewer sees the remaining lifetime, never a new pool.
          ground.actor->despawn( pPlayer );
          if( pPlayer->hasSpawnedActor( visual ) )
            return failed( __LINE__ );
          ground.actor->spawn( pPlayer );
          if( !pPlayer->hasSpawnedActor( visual ) )
            return failed( __LINE__ );
          auto ally = Entity::make_Player();
          ally->initInventory();
          ally->setId( 0x10000004 );
          ally->setTerritoryId( instance.getGuId() );
          ally->setTerritoryTypeId( instance.getTerritoryTypeId() );
          ally->setHp( 100 );
          ally->setIsLogin( false );
          ally->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          ally->setPos( center + Common::Vector3{ 15.f, 0.f, 0.f }, false );
          instance.pushActor( ally );
          helper->addInRangeActor( ally );
          pFight->onEnterRange( ally );
          auto launch = [ & ]( unsigned hp ) {
            boss->setHp( boss->getMaxHp() * hp / 100 );
            for( int i = 0; i < 160 && !boss->hasFlag( Entity::Untargetable ); ++i )
              advance();
            const auto before = boss->getHp();
            boss->takeDamage( 1, false );
            return boss->getHp() == before && boss->hasFlag( Entity::Untargetable ) &&
                   boss->hasFlag( Entity::AutoAttackDisabled ) && boss->getAgentId() == -1;
          };
          for( unsigned hp : { 85, 40 } )
          {
            if( !launch( hp ) )
              return failed( __LINE__ );
            const auto start = now;
            unsigned passes = 0, volleys = 0;
            Action::ActionPtr previous, ice;
            auto approach = boss->getPos();
            auto heading = boss->getRot();
            uint64_t approachAt = 0;
            while( now < start + 35000 && boss->hasFlag( Entity::Untargetable ) )
            {
              advance();
              if( ( boss->getPos() - approach ).lengthSq() > 0.01f || boss->getRot() != heading )
              {
                approach = boss->getPos();
                heading = boss->getRot();
                approachAt = now;
              }
              auto sheet = helper->getSubActor( "Sheet1" )->pAction;
              auto other = helper->getSubActor( "Sheet2" )->pAction;
              if( sheet && sheet->coversPosition( ally->getPos() ) )
                std::swap( sheet, other );
              if( sheet && sheet != ice )
              {
                std::vector< Entity::CharaPtr > affected;
                sheet->snapshotAffectedActors( affected );
                if( !other || !other->coversPosition( ally->getPos() ) || other->getCastActorId() == sheet->getCastActorId() ||
                    affected.size() != 1 || affected.front() != pPlayer )
                  return failed( __LINE__ );
                if( sheet->getId() != 1024 || sheet->getCastTime() != 3000 ||
                    !ids.count( sheet->getCastActorId() ) || !sheet->coversPosition( pPlayer->getPos() ) )
                  return failed( __LINE__ );
                ++volleys;
                ice = sheet;
                pPlayer->setPos( center + Common::Vector3{ 0.f, 0.f, volleys == 1 ? 9.f : -9.f }, false );
                if( sheet->coversPosition( pPlayer->getPos() ) )
                  return failed( __LINE__ );
              }
              auto cast = boss->getCurrentAction();
              if( !cast || cast == previous )
                continue;
              if( cast->getId() != 1026 || cast->getCastTime() != 3000 || !cast->isAreaAttack() )
                return failed( __LINE__ );
              // Every lane, including the perpendicular pass, needs time for
              // warp_end at its final position and facing before the cast.
              if( !approachAt || now - approachAt < 500 || cast->getRot() != heading )
                return failed( __LINE__ );
              approachAt = 0;
              ActorCastPacket warning( *cast );
              if( warning.data().Action != 1026 || warning.data().Dir != cast->getRot() ||
                  warning.data().CastTime != 2.7f || cast->getActionData()->data().Omen != 24 )
                return failed( __LINE__ );
              auto dir = Common::Vector3{ std::sin( cast->getRot() ), 0.f, std::cos( cast->getRot() ) };
              auto side = Common::Vector3{ dir.z, 0.f, -dir.x };
              const auto origin = boss->getPos();
              const auto mid = origin + dir * 24.f;
              if( std::abs( ( mid - center ).lengthSq() ) > 257.f ||
                  !cast->coversPosition( mid + side * 9.9f ) || cast->coversPosition( mid + side * 10.1f ) ||
                  cast->coversPosition( origin - dir ) || cast->coversPosition( origin + dir * 49.f ) ||
                  ( previous && std::abs( std::cos( previous->getRot() - cast->getRot() ) ) > 0.01f ) )
                return failed( __LINE__ );
              previous = cast;
              ++passes;
            }
            if( passes != ( hp == 40 ? 2 : 1 ) || volleys != ( hp == 40 ? 2 : 0 ) ||
                boss->hasFlag( Entity::Untargetable ) || boss->hasFlag( Entity::Immobile ) ||
                boss->getInvincibilityType() != Common::InvincibilityNone ||
                Common::Util::distance( boss->getPos(), pPlayer->getPos() ) > 0.1f ||
                ( hp == 40 && dungeon.icePools().size() != 4 ) )
              return failed( __LINE__ );
            // Crossing 60% or 20% must not start another flight after the landing grace period.
            boss->setHp( boss->getMaxHp() * ( hp == 85 ? 60 : 20 ) / 100 );
            const auto landed = now;
            bool opened = false;
            for( int i = 0; i < 120; ++i )
            {
              advance();
              if( boss->hasFlag( Entity::Untargetable ) )
                return failed( __LINE__ );
              if( auto cast = boss->getCurrentAction(); cast && !opened )
              {
                // Recovery ends 2s after Touchdown. Rime opens the middle phase
                // about 10s after landing, Frost Breath opens the last at 4s.
                const auto delay = hp == 85 ? 8000u : 2200u;
                if( cast->getId() != ( hp == 85 ? 1025 : 1022 ) ||
                    now - landed < delay || now - landed > delay + 300 )
                  return failed( __LINE__ );
                opened = true;
              }
            }
            if( !opened )
              return failed( __LINE__ );
          }
          if( now < ground.expires )
            return failed( __LINE__ );
          ground.actor->spawn( pPlayer );
          if( pPlayer->hasSpawnedActor( visual ) )
            return failed( __LINE__ );
          std::set< uint32_t > airborneIce;
          for( const auto& pool : dungeon.icePools() )
            if( !pPlayer->hasSpawnedActor( pool.actor->getId() ) || !airborneIce.insert( pool.actor->getId() ).second )
              return failed( __LINE__ );
          helper->removeInRangeActor( *ally );
          instance.removeActor( ally );
          // Replay the second takeoff on a fresh pull to test an interrupted volley.
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          if( !dungeon.icePools().empty() || pFight->getBNpc( 4001014 ) == boss )
            return failed( __LINE__ );
          boss = pFight->getBNpc( 4001014 );
          helper = pFight->getBNpc( 4270034 );
          pPlayer->setPos( center, false );
          pFight->onEnterRange( pPlayer );
          boss->addInRangeActor( pPlayer );
          helper->addInRangeActor( pPlayer );
          boss->aggro( pPlayer );
          if( !launch( 85 ) )
            return failed( __LINE__ );
          for( int i = 0; i < 180 && boss->hasFlag( Entity::Untargetable ); ++i )
            advance();
          if( boss->hasFlag( Entity::Untargetable ) || !launch( 40 ) )
            return failed( __LINE__ );
          for( int i = 0; i < 85; ++i )
            advance();
          auto pending = helper->getSubActor( "Sheet1" )->pAction;
          if( !pending || dungeon.icePools().empty() )
            return failed( __LINE__ );
          for( const auto& pool : dungeon.icePools() )
            airborneIce.insert( pool.actor->getId() );
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          for( const auto id : airborneIce )
            if( pPlayer->hasSpawnedActor( id ) )
              return failed( __LINE__ );
          pPlayer->setLoadingComplete( loaded );
          if( !pending->isInterrupted() || !dungeon.icePools().empty() || pFight->getBNpc( 4001014 ) == boss ||
              pFight->getBNpc( 4001014 )->hasFlag( Entity::Untargetable ) )
            return failed( __LINE__ );
          pPlayer->setInvincibilityType( Common::InvincibilityNone );
          pFight->getBNpc( 4001014 )->setHp( 0 );
          tick();
          if( pFight->getStatus() != EncounterStatus::SUCCESS )
            return failed( __LINE__ );
          Logger::info( "Isgebind two takeoffs, lane geometry, ice volleys, tank landings and airborne reset passed" );
          continue;
        }
        if( contentId == 20007 && key == "Rhitahtyn" )
        {
          SimulationClock::Scope clock( now );
          auto boss = pFight->getBNpc( 4267191 );
          auto alone = [&] {
            return !pFight->getBNpc( 4267197 ) && !pFight->getBNpc( 4267200 ) &&
                   !pFight->getBNpc( 4267205 ) && !dungeon.missileWarning() && dungeon.firebombs().empty();
          };
          if( !boss || boss->getBNpcBaseId() != 1439 || boss->getMaxHp() != 140279 || boss->getHp() != 140279 ||
              boss->getAutoAttackId() != 870 || !alone() )
            return failed( __LINE__ );
          pPlayer->setLookAt( Common::CharaLook::Race, 1 );
          pPlayer->setLookAt( Common::CharaLook::Tribe, 1 );
          pPlayer->setClassJob( Common::ClassJob::Lancer );
          pPlayer->setLevel( 49 );
          pPlayer->updateContainer( Common::GearSet0, Common::MainHand, make_Item( 1, 1821 ) );
          pPlayer->calculateStats();
          pPlayer->resetHp();
          const auto start = boss->getPos();
          // Binding a character alone does not register it for ground hazards.
          pPlayer->setPos( start, false );
          instance.pushActor( pPlayer );
          const auto immunity = pPlayer->getInvincibilityType();
          pPlayer->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          auto advance = [&]( int ms ) {
            for( ; ms > 0; ms -= 100 )
            {
              clock.advance( 100 );
              boss->processActions();
              if( auto helper = pFight->getBNpc( 4267205 ) )
                helper->processActions();
              tick();
            }
          };
          auto pull = [&] {
            pPlayer->setPos( start, false );
            boss->addInRangeActor( pPlayer );
            boss->aggro( pPlayer );
            advance( 100 );
          };
          pull();
          boss->setHp( boss->getMaxHp() * 4 / 5 + 1 );
          // A pull at the entrance used to land Shield Skewer from 30 yalms.
          pPlayer->setPos( start + Common::Vector3{ 30, 0, 0 }, false );
          const auto beforeSkewer = instance.getNextActionResultId();
          advance( 2100 );
          if( instance.getNextActionResultId() != beforeSkewer + 1 )
            return failed( __LINE__ );
          pPlayer->setPos( start, false );
          advance( 13000 );
          if( instance.getNextActionResultId() != beforeSkewer + 3 )
            return failed( __LINE__ );
          if( !alone() )
            return failed( __LINE__ );
          boss->setHp( boss->getMaxHp() * 4 / 5 );
          advance( 13600 );
          if( !alone() )
            return failed( __LINE__ );
          pPlayer->setPos( start + Common::Vector3{ 6, 0, 0 }, false );
          advance( 1400 );
          if( dungeon.firebombs().size() != 1 || ( dungeon.firebombs().front().actor->getPos() - start ).lengthSq() > 0.1f )
            return failed( __LINE__ );
          boss->setHp( boss->getMaxHp() * 3 / 5 );
          const auto oldHp = pPlayer->getHp();
          pPlayer->setInvincibilityType( Common::InvincibilityNone );
          pPlayer->setHp( 100 );
          advance( 3000 );
          if( pPlayer->getHp() != 100 )
            return failed( __LINE__ );
          pPlayer->setPos( start, false );
          advance( 3000 );
          if( pPlayer->getHp() != 55 )
            return failed( __LINE__ );
          pPlayer->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          pPlayer->setHp( oldHp );
          advance( 1700 );
          if( pFight->getBNpc( 4267197 ) || pFight->getBNpc( 4267200 ) )
            return failed( __LINE__ );
          advance( 100 );
          for( auto layout : { 4267197u, 4267200u } )
          {
            auto guard = pFight->getBNpc( layout );
            if( !guard || guard->getBNpcBaseId() != 1872 || guard->getMaxHp() != 24057 ||
                guard->getAutoAttackId() != 870 || guard->getPos().x < -670.f || !guard->hateListGetHighest() )
              return failed( __LINE__ );
          }
          // The restarted rotation lays a second fire before the first expires.
          advance( 7500 );
          if( dungeon.firebombs().size() != 2 )
            return failed( __LINE__ );
          advance( 3000 );
          if( dungeon.firebombs().size() != 1 )
            return failed( __LINE__ );
          boss->setHp( boss->getMaxHp() * 2 / 5 );
          advance( 20900 );
          if( dungeon.missileWarning() || !dungeon.firebombs().empty() )
            return failed( __LINE__ );
          advance( 100 );
          if( !dungeon.missileWarning() || ( *dungeon.missileWarning() - start ).lengthSq() > 0.1f )
            return failed( __LINE__ );
          boss->setPos( start + Common::Vector3{ 10, 0, 0 }, false );
          advance( 2400 );
          if( !dungeon.missileWarning() || pFight->getBNpc( 4267205 ) )
            return failed( __LINE__ );
          advance( 100 );
          auto helper = pFight->getBNpc( 4267205 );
          auto cast = helper ? helper->getCurrentAction() : nullptr;
          if( dungeon.missileWarning() || !cast || helper->getMaxHp() != 2673 ||
              !cast->isAreaAttack() || cast->getId() != 1144 || cast->getCastTime() != 2000 ||
              !cast->coversPosition( start - Common::Vector3{ 14, 0, 0 } ) ||
              cast->coversPosition( start + Common::Vector3{ 16, 0, 0 } ) )
            return failed( __LINE__ );
          helper->addInRangeActor( pPlayer );
          std::vector< Entity::CharaPtr > hits;
          if( !cast->snapshotAffectedActors( hits ) || std::find( hits.begin(), hits.end(), pPlayer ) == hits.end() )
            return failed( __LINE__ );
          pFight->setStatus( EncounterStatus::FAIL );
          advance( 200 );
          auto fresh = pFight->getBNpc( 4267191 );
          if( !fresh || fresh == boss || !alone() )
            return failed( __LINE__ );
          boss = fresh;
          pull();
          boss->setHp( boss->getMaxHp() / 4 );
          advance( 8200 );
          if( !pFight->getBNpc( 4267197 ) || !pFight->getBNpc( 4267200 ) || pFight->getBNpc( 4267205 ) )
            return failed( __LINE__ );
          advance( 15500 );
          if( !pFight->getBNpc( 4267205 ) || dungeon.firebombs().empty() )
            return failed( __LINE__ );
          boss->takeDamage( boss->getHp(), false );
          advance( 200 );
          pPlayer->setInvincibilityType( immunity );
          if( pFight->getStatus() != EncounterStatus::SUCCESS || !dungeon.firebombs().empty() ||
              instance.getState() != InstanceContentState::DutyFinished || pFight->getBNpc( 4267205 ) ||
              pFight->getBNpc( 4267197 ) || pFight->getBNpc( 4267200 ) )
            return failed( __LINE__ );
          Logger::info( "Cape Westwind gate guards, Firebomb, missile snapshot, wipe and burst clear passed" );
          continue;
        }
        if( contentId == 20003 && key == "Garuda" )
        {
          SimulationClock::Scope clock( now );
          // Opening relative to the first combat tick. Slipstream follows the
          // Friction, Downburst and Wicked Wheel sequence in the original duty.
          const auto& ground = def.actions.at( 1644 );
          const std::array< uint32_t, 4 > offsets{ 800, 8600, 15000, 32200 };
          const std::array< uint32_t, 4 > periods{ 17600, 15500, 32500, 39000 };
          if( ground.size() != offsets.size() )
            return failed( __LINE__ );
          for( size_t i = 0; i < ground.size(); ++i )
            if( ground[ i ].rotation.front() != 656 + i || ground[ i ].initialDelayMs != offsets[ i ] ||
                ground[ i ].cooldownMs != periods[ i ] )
              return failed( __LINE__ );
          auto boss = pFight->getBNpc( 4246177 );
          auto rock = pFight->getBNpc( 4246138 );
          auto other = pFight->getBNpc( 4246139 );
          static_assert( HowlingEye::blastPotency( 0 ) > 3500 && HowlingEye::blastPotency( 12 ) == 1000 );
          for( unsigned sections = 1; sections <= 12; ++sections )
            if( HowlingEye::blastPotency( sections ) >= HowlingEye::blastPotency( sections - 1 ) )
              return failed( __LINE__ );
          static_assert( HowlingEye::modelState( 5474 ) == 26 && HowlingEye::modelState( 5473 ) == 27 &&
                         HowlingEye::modelState( 2737 ) == 27 && HowlingEye::modelState( 2736 ) == 28 &&
                         HowlingEye::modelState( 1 ) == 28 && HowlingEye::modelState( 0 ) == 29 );
          if( !boss || boss->getMaxHp() != 47300 || !rock || !other || rock->getHp() != 8210 || rock->getBNpcBaseId() != 237 ||
              NpcSpawnPacket( *rock, *pPlayer ).data().State[ 2 ] != 26 ||
              !rock->hasFlag( Entity::PassiveObject ) || !rock->hasFlag( Entity::Untargetable ) )
            return failed( __LINE__ );
          const Common::Vector3 center{ 0.f, -2.f, 0.f };
          boss->setPos( center, false );
          pPlayer->setPos( center, false );
          // A real territory tick also puts the friendly rocks in range.
          // Ordinary queued damage must not hit them a second time.
          for( uint32_t layout = 4246138; layout <= 4246141; ++layout )
            boss->addInRangeActor( pFight->getBNpc( layout ) );
          boss->aggro( pPlayer );
          tick();
          auto behind = rock->getPos() * 1.5f;
          auto inFront = rock->getPos() * 0.5f;
          boss->setRot( 0.f );
          Action::Action slipstream( boss, 659, 0 );
          slipstream.setTargetId( boss->getId() );
          slipstream.setPos( center );
          if( !slipstream.init( 175 ) || slipstream.getCastTime() != 2500 ||
              !slipstream.coversPosition( { 0, -2, 4 } ) || slipstream.coversPosition( { 0, -2, -4 } ) )
            return failed( __LINE__ );
          Action::Action earlySong( boss, 667, 0 );
          earlySong.setTargetId( boss->getId() );
          if( !earlySong.init( 320 ) || earlySong.coversPosition( behind ) || !earlySong.coversPosition( inFront ) )
            return failed( __LINE__ );
          auto erode = [&] {
            Action::Action friction( boss, 656, 0 );
            friction.setPos( rock->getPos() );
            if( !friction.init( 115 ) )
              return false;
            friction.buildActionResults();
            return true;
          };
          // Eight Frictions leave 282 HP. Show debris only as each third is lost.
          for( unsigned i = 1; i <= 8; ++i )
          {
            if( !erode() || rock->getHp() != 8210 - 991 * i || other->getHp() != 8210 || earlySong.coversPosition( behind ) ||
                NpcSpawnPacket( *rock, *pPlayer ).data().State[ 2 ] != 26 + i / 3 )
              return failed( __LINE__ );
          }
          // Verify actual hit selection on the last section as well as the
          // navigation preview. The next cast sees the newly open lane.
          boss->addInRangeActor( pPlayer );
          pPlayer->setPos( behind, false );
          earlySong.buildActionResults();
          const auto& hits = earlySong.getHitCharas();
          if( std::find( hits.begin(), hits.end(), pPlayer ) != hits.end() ||
              std::find( hits.begin(), hits.end(), other ) != hits.end() )
            return failed( __LINE__ );
          // Mistral Song destroys this pillar but the breaking hit still grants cover.
          if( rock->getHp() || other->getHp() != 8210 - 755 ||
              NpcSpawnPacket( *rock, *pPlayer ).data().State[ 2 ] != 29 )
            return failed( __LINE__ );
          std::vector< Entity::CharaPtr > exposed;
          earlySong.snapshotAffectedActors( exposed );
          if( std::find( exposed.begin(), exposed.end(), pPlayer ) == exposed.end() )
            return failed( __LINE__ );
          pPlayer->setPos( center, false );
          tick();
          if( rock->isAlive() || other->getHp() != 7455 || !earlySong.coversPosition( behind ) ||
              !instance.getEObjByName( "sgbg_r1fa_a_rockcol" )->getPermissionInvisibility() ||
              instance.getEObjByName( "sgbg_r1fa_a_rockcol_1" )->getPermissionInvisibility() )
            return failed( __LINE__ );
          // Burst across all HP gates. Each departure must still have its own
          // return, cast and recovery. Let one feather reach a living pillar.
          const auto immunity = pPlayer->getInvincibilityType();
          pPlayer->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          boss->setHp( boss->getMaxHp() * 2 / 5 );
          unsigned waves = 0, jumps = 0, gusts = 0;
          bool hidden = false, featherHit = false;
          std::set< uint32_t > seen;
          Entity::BNpcPtr survivor;
          Common::Vector3 start{};
          uint64_t spawned = 0;
          Action::ActionPtr previous, windCast;
          uint64_t blastEnd = 0, lastPulse = 0;
          auto pillarHp = [&] {
            unsigned total = 0;
            for( unsigned id = 4246138; id <= 4246141; ++id )
              total += pFight->getBNpc( id )->getHp();
            return total;
          };
          const auto before = now;
          for( int i = 0; i < 1800; ++i )
          {
            clock.advance( 100 );
            boss->processActions();
            if( auto wind = pFight->getBNpc( 4246419 ) )
              wind->processActions();
            const auto priorHp = pillarHp();
            tick();
            hidden |= boss->hasFlag( Entity::Untargetable );
            auto cast = boss->getCurrentAction();
            if( cast && cast != previous &&
                ( ( cast->getId() >= 660 && cast->getId() <= 662 ) || cast->getId() == 667 ) )
            {
              const auto id = cast->getId();
              const auto pos = boss->getPos();
              Logger::info( "Garuda transition {} action {} at {},{} after {} ms", jumps, id, pos.x, pos.z, now - before );
              if( !hidden || !boss->hasFlag( Entity::Immobile ) || boss->hasFlag( Entity::Untargetable ) ||
                  cast->getCastTime() != ( id == 662 ? 4000 : 3000 ) )
                return failed( __LINE__ );
              if( jumps < 2 )
              {
                auto cover = pFight->getBNpc( jumps ? 4246139 : 4246141 );
                auto delta = cover->getPos() - pos;
                if( id != 667 || pFight->getSafeRadius() != 20.f || ( jumps ? pos.z < 17.f : pos.z > -17.f ) ||
                    cast->coversPosition( pos + delta * 1.3f ) || !cast->coversPosition( pos + delta * 0.6f ) ||
                    !cast->coversPosition( pos + delta * 1.3f + Common::Vector3{ 5.f, 0.f, 0.f } ) )
                  return failed( __LINE__ );
              }
              else if( jumps == 2 )
              {
                blastEnd = now + cast->getCastTime();
                if( waves != 3 || id != 662 || ( pos - center ).lengthSq() > 0.1f || !cast->coversPosition( behind ) )
                  return failed( __LINE__ );
              }
              else if( jumps == 3 )
              {
                const Common::Vector3 forward{ std::sin( boss->getRot() ), 0, std::cos( boss->getRot() ) };
                if( id != 660 || !gusts || now < blastEnd + 39000 || now > blastEnd + 43000 ||
                    !cast->coversPosition( pos + forward * 5.f ) ||
                    cast->coversPosition( pos - forward * 5.f ) )
                  return failed( __LINE__ );
              }
              else if( id != 661 || pos.z > -17.f || cast->coversPosition( { 0, -2, 11 } ) )
                return failed( __LINE__ );
              hidden = false;
              ++jumps;
            }
            previous = cast;
            std::vector< Entity::BNpcPtr > fresh;
            for( const auto& [ id, actor ] : instance.getBNpcs() )
              if( actor->getBNpcNameId() == 1647 && actor->isAlive() && seen.insert( id ).second )
                fresh.push_back( actor );
            if( !fresh.empty() )
            {
              Logger::info( "Garuda wave {} with {} plumes", waves, fresh.size() );
              if( fresh.size() != ( waves == 0 ? 6 : 8 ) || waves > 3 )
                return failed( __LINE__ );
              for( auto& plume : fresh )
              {
                if( plume->getMaxHp() != 215 || !pFight->isPriorityTarget( *plume ) ||
                    plume->getLayoutId() != ( waves < 2 ? 4246290 : 4246291 ) )
                  return failed( __LINE__ );
                if( !waves && !survivor )
                {
                  survivor = plume;
                  start = plume->getPos();
                  spawned = now;
                }
                else
                  plume->takeDamage( plume->getHp(), false );
              }
              ++waves;
            }
            if( survivor && survivor->isAlive() )
            {
              const auto age = now - spawned;
              if( age == 2000 )
              {
                // Shadowbind supplies LockMovement explicitly in 3.3.
                const auto flags = static_cast< uint32_t >( Common::StatusEffectFlag::LockMovement );
                survivor->addStatusEffect( StatusEffect::make_StatusEffect( 13, pPlayer, survivor, 6000,
                    std::vector< Action::StatusModifier >{}, flags, 1000 ) );
              }
              if( age <= 4000 && Common::Util::distance( start, survivor->getPos() ) > 0.01f )
                return failed( __LINE__ );
              if( age == 4000 )
                survivor->removeSingleStatusEffectById( 13 );
              if( age == 4100 )
              {
                const auto moved = Common::Util::distance( start, survivor->getPos() );
                if( moved < 0.1f || moved > 0.3f )
                  return failed( __LINE__ );
              }
            }
            if( survivor && !survivor->isAlive() && !featherHit )
            {
              if( priorHp - pillarHp() != 745 || Common::Util::distance( survivor->getPos(), start ) < 5.f )
                return failed( __LINE__ );
              featherHit = true;
            }
            if( auto wind = pFight->getBNpc( 4246419 ) )
            {
              auto pulse = wind->getCurrentAction();
              if( pFight->getSafeRadius() != 11.f )
                return failed( __LINE__ );
              if( pulse && windCast != pulse )
              {
                if( pulse->getId() != 664 || pulse->coversPosition( { 11, -2, 0 } ) ||
                    !pulse->coversPosition( { 13, -2, 0 } ) ||
                    ( lastPulse ? now - lastPulse != 5200 : now < blastEnd + 15900 || now > blastEnd + 16300 ) )
                  return failed( __LINE__ );
                lastPulse = now;
                ++gusts;
              }
              windCast = pulse;
            }
            if( jumps == 5 )
              break;
          }
          pPlayer->setInvincibilityType( immunity );
          if( jumps != 5 || waves != 4 || !featherHit || gusts < 2 )
            return failed( __LINE__ );
          for( unsigned id = 4246138; id <= 4246141; ++id )
            if( pFight->getBNpc( id )->isAlive() )
              return failed( __LINE__ );
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          tick();
          if( pFight->getBNpc( 4246419 ) || pFight->getSafeRadius() || pFight->getBNpc( 4246177 ) == boss )
            return failed( __LINE__ );
          for( unsigned id = 4246138; id <= 4246141; ++id )
          {
            auto fresh = pFight->getBNpc( id );
            auto name = id == 4246138 ? "sgbg_r1fa_a_rockcol" : "sgbg_r1fa_a_rockcol_" + std::to_string( id - 4246138 );
            if( !fresh || fresh->getHp() != 8210 || fresh->getMaxHp() != 8210 || NpcSpawnPacket( *fresh, *pPlayer ).data().State[ 2 ] != 26 ||
                instance.getEObjByName( name )->getPermissionInvisibility() )
              return failed( __LINE__ );
          }
          Logger::info( "Garuda individual monolith damage, cover, Aerial Blast and reset passed" );
        }
        if( name == "totorak" && key == "Graffias" )
        {
          auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
          if( !testTotoRakSlimeCombat( instance, now ) )
            return failed( __LINE__ );
          constexpr uint32_t webLayouts[] = { 3911096, 3911098, 3911103, 3911107, 3911110, 3911100, 3911106, 3911109, 3911111 };
          pPlayer->setLoadingComplete( true );
          for( size_t i = 0; i < std::size( webLayouts ); ++i )
          {
            const auto wallName = "unknown_" + std::to_string( i + 6 );
            auto wall = instance.getEObjByName( wallName );
            if( !wall )
              return failed( __LINE__ );
            pPlayer->setPos( wall->getPos(), false );
            if( i == 0 )
              instance.pushActor( pPlayer );
            scripts.onInstanceUpdate( instance, now += 100 );
            auto web = instance.getActiveBNpcByLayoutId( webLayouts[ i ] );
            if( !web || web->getMaxHp() != 327 || !gateMatches( wallName, true ) )
              return failed( __LINE__ );

            // Give the combat controller time to lose aggro and retreat between hits.
            auto pos = web->getPos();
            pos.z += 2.f;
            pPlayer->setPos( pos, false );
            if( !instance.getNaviProvider()->visible( pos, web->getPos(), web->getId() ) )
            {
              Logger::error( "Web layout {} cannot be targeted through its own barrier", webLayouts[ i ] );
              return failed( __LINE__ );
            }
            web->takeDamage( 40, false );
            for( int step = 0; step < 75; ++step )
            {
              instance.getNaviProvider()->update( 0.1f );
              web->update( now += 100 );
            }
            if( !web->hateListHasActor( pPlayer ) || web->getHp() != web->getMaxHp() - 40 || !gateMatches( wallName, true ) )
            {
              Logger::error( "Sticky web layout {} has {} HP, aggro {}, reachable {}", webLayouts[ i ], web->getHp(),
                             web->hateListHasActor( pPlayer ), instance.getNaviProvider()->isPointReachable( web->getPos(), pos ) );
              return failed( __LINE__ );
            }
            web->takeDamage( web->getHp(), false );
            scripts.onInstanceUpdate( instance, now += 100 );
            scripts.onInstanceUpdate( instance, now += 100 );
            if( !gateMatches( wallName, false ) || web->isAlive() )
              return failed( __LINE__ );
          }
          auto slow = pPlayer->getStatusEffectById( 67 );
          if( !slow || slow->getParam() != 30 )
            return failed( __LINE__ );
          {
            SimulationClock::Scope clock( now );
            for( int step = 0; step < 6; ++step )
            {
              clock.advance( 1000 );
              pPlayer->updateStatusEffects();
              scripts.onInstanceUpdate( instance, now += 1000 );
              if( pPlayer->getStatusEffectById( 67 ) != slow )
                return failed( __LINE__ );
            }
          }
          scripts.onInstancePlayerRemoved( { instance, *pPlayer } );
          if( pPlayer->hasStatusEffect( 67 ) )
            return failed( __LINE__ );
          scripts.onInstanceUpdate( instance, now += 100 );
          if( !pPlayer->hasStatusEffect( 67 ) )
            return failed( __LINE__ );
          scripts.onInstanceStateChange( { instance, InstanceContentState::DutyInProgress, InstanceContentState::DutyReset } );
          if( pPlayer->hasStatusEffect( 67 ) )
            return failed( __LINE__ );
          auto pod = instance.getActiveBNpcByLayoutId( 3679648 );
          if( !pod || pod->getMaxHp() != 595 || !pod->isAlive() || !pod->hasFlag( Entity::Immobile ) ||
              !pod->hasFlag( Entity::TurningDisabled ) || pod->getAgentId() != -1 )
            return failed( __LINE__ );
          pPlayer->setPos( pod->getPos(), false );
          pod->addInRangeActor( pPlayer );
          const auto facing = pod->getRot();
          pod->onActionHostile( pPlayer, 1 );
          pod->update( now += 100 );
          // Moving away after triggering the fuse still consumes the pod.
          pPlayer->setPos( pod->getPos() + Common::Vector3{ 10.f, 0.f, 0.f }, false );
          pod->update( now += 2400 );
          if( !pod->isAlive() || pod->getRot() != facing || pod->getTargetId() != Common::INVALID_GAME_OBJECT_ID )
            return failed( __LINE__ );
          pod->update( now += 100 );
          if( pod->isAlive() )
            return failed( __LINE__ );
          pod->removeInRangeActor( *pPlayer );
          auto boss = pFight->getBNpc( 3446839 );
          pPlayer->setPos( instance.getEObjByName( "unknown_14" )->getPos(), false );
          scripts.onInstanceUpdate( instance, now += 100 );
          if( !pPlayer->hasStatusEffect( 67 ) )
            return failed( __LINE__ );
          pPlayer->setPos( boss->getPos(), false );
          scripts.onInstanceUpdate( instance, now += 100 );
          if( pPlayer->hasStatusEffect( 67 ) )
            return failed( __LINE__ );
          auto timedSlow = StatusEffect::make_StatusEffect( 67, boss, pPlayer, 5000, 1000 );
          timedSlow->setParam( 30 );
          pPlayer->addStatusEffect( timedSlow );
          scripts.onInstanceUpdate( instance, now += 100 );
          if( pPlayer->getStatusEffectById( 67 ) != timedSlow )
            return failed( __LINE__ );
          pPlayer->removeSingleStatusEffectById( 67 );
          pFight->onEnterRange( pPlayer );
          boss->aggro( pPlayer );
          tick();
          pFight->onLockout();
          boss->setHp( boss->getMaxHp() * 75 / 100 );
          tick();
          auto mite = pFight->getBNpc( 3656506 );
          if( !mite || NpcSpawnPacket( *mite, *pPlayer ).data().ObjType != 5 || pFight->getBNpc( 3877515 ) )
            return failed( __LINE__ );
          pPlayer->addInRangeActor( boss );
          for( int i = 0; i < 17; ++i )
            tick();
          if( boss->getCurrentAction() )
            return failed( __LINE__ );
          boss->setHp( boss->getMaxHp() * 56 / 100 );
          tick();
          const auto exposedAt = now;
          tick();
          auto tail = pFight->getBNpc( 3877515 );
          if( !gateMatches( "sgvf_w_lvd_b0118", true ) || !tail || !instance.getActiveBNpcByLayoutId( 3853665 ) ||
              !pFight->isPriorityTarget( *tail ) || boss->hasFlag( Entity::Immobile ) ||
              boss->hasFlag( Entity::Untargetable ) || boss->getInvincibilityType() != Common::InvincibilityStayAlive )
            return failed( __LINE__ );
          // Only lethal damage is deferred while the final pair is pending.
          const auto beforeHit = boss->getHp();
          boss->takeDamage( 1, false );
          if( boss->getHp() + 1 != beforeHit )
            return failed( __LINE__ );
          NpcSpawnPacket target( *tail, *pPlayer );
          if( target.data().ObjType != 1 || target.data().ParentId != boss->getId() || target.data().NpcId != 266 ||
              target.data().PartsState[ 1 ] != 0 || ( target.data().Flag & 8 ) ||
              NpcSpawnPacket( *boss, *pPlayer ).data().PartsState[ 1 ] != 0 )
            return failed( __LINE__ );
          // The supporting wave has completed, but the live tail still follows Graffias.
          boss->setPos( boss->getPos() + Common::Vector3{ -0.5f, 0.f, 0.f } );
          boss->setRot( boss->getRot() + 1.f );
          tick();
          if( Common::Util::distance( boss->getPos(), tail->getPos() ) > 0.001f || tail->getRot() != boss->getRot() )
            return failed( __LINE__ );
          while( now - exposedAt < 3100 && !boss->getCurrentAction() )
            tick();
          auto thrust = boss->getCurrentAction();
          if( now - exposedAt < 2700 || !thrust || thrust->isInterrupted() || thrust->getId() != 702 || thrust->getCastTime() != 2000 ||
              thrust->getCastActorId() != boss->getId() || tail->getCurrentAction() )
            return failed( __LINE__ );
          thrust->interrupt();
          boss->setCurrentAction( nullptr );
          const auto bodyHp = boss->getHp();
          tail->takeDamage( tail->getHp(), false );
          tick();
          if( tail->isAlive() || boss->getHp() != bodyHp || NpcSpawnPacket( *boss, *pPlayer ).data().PartsState[ 1 ] != 2 )
            return failed( __LINE__ );
          // The last pair arrives independently of the broken tail.
          boss->setHp( boss->getMaxHp() * 30 / 100 );
          tick();
          if( !pFight->getBNpc( 3656508 ) || !pFight->getBNpc( 3656509 ) ||
              boss->getInvincibilityType() != Common::InvincibilityNone )
            return failed( __LINE__ );
          // Cross the next recast window with the part broken.
          for( int i = 0; i < 290; ++i )
          {
            tick();
            if( auto cast = boss->getCurrentAction() )
            {
              if( cast->getId() == 702 )
                return failed( __LINE__ );
              cast->interrupt();
              boss->setCurrentAction( nullptr );
            }
          }
          pPlayer->removeInRangeActor( *boss );
          // Graffias uses a different pod template from the corridor hazards.
          auto perimeter = instance.getActiveBNpcByLayoutId( 3853665 );
          const auto posBefore = perimeter->getPos();
          const auto rotBefore = perimeter->getRot();
          const auto hpBefore = perimeter->getHp();
          perimeter->aggro( pPlayer );
          Entity::applyCombatDamage( *perimeter, pPlayer, 1, 1, false );
          perimeter->update( now + 4000 );
          if( hpBefore != 595 || perimeter->getHp() + 1 != hpBefore || perimeter->getAgentId() != -1 ||
              perimeter->getTargetId() != Common::INVALID_GAME_OBJECT_ID || perimeter->getCurrentAction() ||
              perimeter->getRot() != rotBefore || Common::Util::distance( perimeter->getPos(), posBefore ) > 0.f )
            return failed( __LINE__ );
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          auto replacement = pFight->getBNpc( 3446839 );
          if( pFight->getStatus() != EncounterStatus::IDLE || !replacement || replacement == boss ||
              NpcSpawnPacket( *replacement, *pPlayer ).data().PartsState[ 1 ] != 0 ||
              pFight->getBNpc( 3877515 ) || instance.getActiveBNpcByLayoutId( 3853665 ) ||
              pFight->getBNpc( 3656508 ) || pFight->getBNpc( 3656509 ) ||
              pFight->getBNpc( 3656506 ) || pFight->getBNpc( 3862492 ) || !gateMatches( "sgvf_w_lvd_b0118", false ) ||
              !gateMatches( "unknown_5", false ) || !dungeon.getCheckpoint() || !counterAndFlags( 0, 7 ) )
            return failed( __LINE__ );
          Logger::info( "Toto-Rak sticky web, Leaden, pod fuse, Graffias tail attachment, break, wipe cleanup and checkpoint passed" );
        }
        if( key == "Briaxio" )
        {
          const auto checkDebuff = [ & ]( uint32_t layout, uint32_t action, uint32_t status ) {
            auto source = pFight->getBNpc( layout );
            auto target = makeCombatTarget( source );
            source->setRot( 0.f );
            target->setPos( source->getPos() + Common::Vector3{ 0.f, 0.f, 2.f }, false );
            source->addInRangeActor( target );
            Action::Action ability( source, action, 0 );
            ability.setTargetId( action == 389 ? source->getId() : target->getId() );
            ability.setPos( source->getPos() );
            if( !ability.init() )
              return false;
            ability.buildActionResults();
            resolveActionResults();
            source->removeInRangeActor( *target );
            return target->hasStatusEffect( status );
          };
          if( !checkDebuff( 3726291, 1117, 7 ) || !checkDebuff( 3920373, 389, 6 ) ||
              !checkDebuff( 3651425, 1118, 17 ) )
            return failed( __LINE__ );
          auto boss = pFight->getBNpc( 3651425 );
          pPlayer->setPos( boss->getPos(), false );
          boss->aggro( pPlayer );
          if( def.waves.size() != 5 )
            return failed( __LINE__ );
          for( const auto& wave : def.waves )
          {
            if( pFight->getBNpc( wave.layouts.front() ) )
              return failed( __LINE__ );
            boss->setHp( boss->getMaxHp() * ( wave.hpMax - 1 ) / 100 );
            tick();
            auto add = pFight->getBNpc( wave.layouts.front() );
            if( !add || !add->isAlive() || add->hateListGetHighest() != pPlayer )
              return failed( __LINE__ );
          }
          // Defeating the leader frees all surviving creatures.
          boss->setHp( 0 );
          tick();
          if( pFight->getStatus() != EncounterStatus::SUCCESS || instance.getState() != InstanceContentState::DutyFinished )
            return failed( __LINE__ );
          continue;
        }
        if( key == "Stikflix" )
        {
          auto boss = pFight->getBNpc( 3649693 );
          auto volley = [ & ]( uint32_t action ) {
            size_t casts = 0;
            for( const auto& npc : def.participants )
            {
              auto bomb = pFight->getBNpc( npc.layoutId );
              if( bomb == boss )
                continue;
              if( !bomb->hasFlag( Entity::Untargetable ) )
                return size_t{ 0 };
              if( auto cast = bomb->getCurrentAction() )
              {
                if( cast->getId() != action || !cast->isAreaAttack() )
                  return size_t{ 0 };
                ++casts;
              }
            }
            return casts;
          };
          for( int attempt = 0; attempt < 2; ++attempt )
          {
            pPlayer->setPos( boss->getPos(), false );
            boss->aggro( pPlayer );
            tick();
            tick();
            now += 1600;
            tick();
            if( volley( 405 ) != 3 )
              return failed( __LINE__ );
            if( attempt == 0 )
            {
              pFight->setStatus( EncounterStatus::FAIL );
              tick();
              boss = pFight->getBNpc( 3649693 );
              if( !boss || volley( 405 ) || pFight->getStatus() != EncounterStatus::IDLE )
                return failed( __LINE__ );
            }
          }
          for( const auto& npc : def.participants )
            pFight->getBNpc( npc.layoutId )->setCurrentAction( nullptr );
          boss->setHp( boss->getMaxHp() / 10 );
          now += 6600;
          tick();
          if( volley( 1921 ) != 1 )
            return failed( __LINE__ );
          boss->setHp( 0 );
          tick();
          if( pFight->getStatus() != EncounterStatus::SUCCESS || instance.getState() != InstanceContentState::DutyFinished )
            return failed( __LINE__ );
          continue;
        }
        if( key == "Bockman" )
        {
          auto boss = pFight->getBNpc( 3757576 );
          pPlayer->setPos( boss->getPos(), false );
          boss->aggro( pPlayer );
          boss->setHp( boss->getMaxHp() / 2 );
          tick();
          auto skeleton = pFight->getBNpc( 3794370 );
          if( !skeleton || !skeleton->isAlive() )
            return failed( __LINE__ );
          boss->setHp( 0 );
          tick();
          if( pFight->getStatus() != EncounterStatus::SUCCESS || instance.getState() != InstanceContentState::DutyFinished )
            return failed( __LINE__ );
          continue;
        }
        if( key == "ToxicBattrap" )
        {
          auto boss = pFight->getBNpc( 3746647 );
          pPlayer->setPos( boss->getPos(), false );
          instance.pushActor( pPlayer );
          boss->aggro( pPlayer );
          tick();
          if( !pPlayer->hasStatusEffect( 18 ) )
            return failed( __LINE__ );
          pPlayer->removeSingleStatusEffectById( 18 );
          const auto away = boss->getPos() + Common::Vector3{ 10.f, 0.f, 0.f };
          boss->setPos( away, false );
          pPlayer->setPos( away, false );
          tick();
          if( pPlayer->hasStatusEffect( 18 ) )
            return failed( __LINE__ );
          now += 15000;
          tick();
          if( !pPlayer->hasStatusEffect( 18 ) )
            return failed( __LINE__ );
          pPlayer->removeSingleStatusEffectById( 18 );
        }
        if( key == "Swarmpoint" )
        {
          // All eight pairs from the entry capture. Pulling one must leave the leader idle.
          const uint32_t pairs[][ 3 ] = {
            { 2, 3804020, 3804021 }, { 3, 3804023, 3804024 }, { 5, 3804030, 3804031 }, { 6, 3804032, 3804053 },
            { 9, 3804049, 3804050 }, { 10, 2083867, 2083868 }, { 14, 2083870, 3804069 }, { 15, 2083876, 3804079 }
          };
          for( const auto& pair : pairs )
            for( auto layout : { pair[ 1 ], pair[ 2 ] } )
            {
              auto mob = pFight->getBNpc( layout );
              if( !mob || mob->getLevel() != 20 || mob->getMaxHp() != 445 )
                return failed( __LINE__ );
              auto packet = NpcSpawnPacket( *mob, *pPlayer ).data();
              if( packet.ActiveType != 2 || packet.LinkGroup != pair[ 0 ] || packet.LinkRange != 20 ||
                  packet.ContentId != instance.getDirectorId() || packet.Flag != 0 )
                return failed( __LINE__ );
            }
          auto boss = pFight->getBNpc( 2083864 );
          auto staff = pFight->getBNpc( 3804030 );
          auto shield = pFight->getBNpc( 3804031 );
          pPlayer->setPos( staff->getPos(), false );
          shield->addInRangeActor( pPlayer );
          staff->addInRangeActor( shield );
          staff->aggro( pPlayer );
          shield->setHp( 120 );
          tick();
          auto cast = staff->getCurrentAction();
          if( boss->hateListGetHighest() || !shield->hateListGetHighest() || shield->getCurrentAction() ||
              !cast || cast->getId() != 1009 || cast->getTargetId() != shield->getId() )
            return failed( __LINE__ );
          cast->interrupt();
          staff->setCurrentAction( nullptr );
          cast->execute(); // A late completion cannot heal after an interrupt.
          resolveActionResults();
          if( !cast->isInterrupted() || shield->getHp() != 120 )
            return failed( __LINE__ );
          now += 5000;
          tick();
          auto retry = staff->getCurrentAction();
          if( !retry || retry == cast || retry->getId() != 1009 || retry->getTargetId() != shield->getId() )
            return failed( __LINE__ );
          retry->execute();
          staff->setCurrentAction( nullptr );
          resolveActionResults();
          if( shield->getHp() <= 120 )
            return failed( __LINE__ );
          staff->removeInRangeActor( *shield );
          shield->removeInRangeActor( *pPlayer );
          pPlayer->setPos( boss->getPos(), false );
          boss->aggro( pPlayer );
          tick();
          if( !pFight->getBNpc( 3804020 )->hateListGetHighest() )
            return failed( __LINE__ );
        }
        if( key == "Teratotaur" )
        {
          auto boss = pFight->getBNpc( 4002742 );
          if( !boss || boss->getMaxHp() != 23879 || boss->getAutoAttackId() != 870 ||
              def.waves.size() != 1 || def.waves.front().hpMax != 75 || def.waves.front().layouts.size() != 2 )
            return failed( __LINE__ );
          for( auto layout : { 4002730u, 4002804u, 4002828u, 4064830u } )
          {
            auto facer = instance.getActiveBNpcByLayoutId( layout );
            if( !facer || facer->getMaxHp() != 2732 || facer->getAutoAttackId() )
              return failed( __LINE__ );
          }
          pPlayer->setPos( boss->getPos(), false );
          boss->aggro( pPlayer );
          tick();
          dungeon.applyDoom( boss, pPlayer );
          if( !pPlayer->hasStatusEffect( 210 ) || !dungeon.partyDestination() )
            return failed( __LINE__ );
          now += 11000;
          tick();
          if( !pPlayer->isAlive() || !pPlayer->hasStatusEffect( 210 ) )
            return failed( __LINE__ );
          pPlayer->setPos( *dungeon.partyDestination(), false );
          tick();
          if( pPlayer->hasStatusEffect( 210 ) || dungeon.partyDestination() )
            return failed( __LINE__ );
        }
        if( key == "FirstSeal" )
        {
          auto head = pFight->getBNpc( 4002765 );
          head->setPos( head->getPos() + Common::Vector3{ 8.f, 0.f, 0.f }, false );
          head->setHp( 0 );
          tick();
          if( head == pFight->getBNpc( 4002765 ) || !gateMatches( "Sealeddoor", true ) )
            return failed( __LINE__ );
        }
        if( key == "Judgment" )
        {
          auto mob = pFight->getBNpc( 4003473 );
          const auto start = mob->getPos();
          pPlayer->setPos( start, false );
          instance.pushActor( pPlayer );
          pFight->onEnterRange( pPlayer );
          mob->aggro( pPlayer );
          tick();
          pPlayer->setPos( start - Common::Vector3{ 35.f, 0.f, 0.f }, false );
          now += 1500;
          tick();
          if( pFight->getStatus() != EncounterStatus::ACTIVE || pFight->getBNpc( 4003473 ) != mob ||
              !mob->hateListHasActor( pPlayer ) || pFight->isPositionInside( pPlayer->getPos() ) )
            return failed( __LINE__ );
          pPlayer->setPos( start, false );
        }
        if( key == "TempleGuardian" && solveScales )
        {
          instance.getEncounter( "FruitSeal" )->getBNpc( 4002776 )->setHp( 0 );
          instance.getEncounter( "FlameSeal" )->getBNpc( 4002777 )->setHp( 0 );
          tick();
          for( auto object : { "TheHelmofMight", "TheGemofAffluence", "TheFlameofMagic", "TheFruitofKnowledge",
                               "Stonepedestal", "Stonepedestal_1", "Stonepedestal_2", "Stonepedestal_3" } )
            use( object );
        }
        if( name == "theVault" && key == "Nave" )
        {
          auto enemy = pFight->getBNpc( 70003401 );
          if( !enemy || monsterBaseExp( *enemy ) != 4562 )
            return failed( __LINE__ );
          Logger::info( "Dungeon kill XP passed for Copperbell and the Vault" );
        }
        if( name == "sohmAl" )
        {
          if( key == "Pollen" )
          {
            auto recorded = pFight->getBNpc( 70003701 );
            auto estimated = pFight->getBNpc( 70003702 );
            if( !recorded || !estimated || monsterBaseExp( *recorded ) != 2663 || monsterBaseExp( *estimated ) != 2661 )
              return failed( __LINE__ );
          }
          auto matches = [ & ]( uint32_t layout, uint32_t hp, uint32_t attack, uint32_t exp, uint16_t model ) {
            auto boss = pFight->getBNpc( layout );
            return boss && boss->getModelChara() == model && boss->getMaxHp() == hp &&
                   boss->getAutoAttackId() == attack && monsterBaseExp( *boss ) == exp;
          };
          if( ( key == "Raskovnik" && !matches( 70003716, 120175, 872, 30113, 1072 ) ) ||
              ( key == "Myath" && !matches( 70003733, 141075, 870, 46640, 943 ) ) ||
              ( key == "Tioman" && !matches( 70003742, 172425, 870, 83158, 977 ) ) )
            return failed( __LINE__ );
          if( key == "Myath" )
          {
            auto boss = pFight->getBNpc( 70003733 );
            pPlayer->setPos( boss->getPos(), false );
            boss->aggro( pPlayer );
            boss->setHp( boss->getMaxHp() / 2 );
            tick();
            auto first = pFight->getBNpc( 70003726 );
            if( instance.getCurrentBGM() != 257 )
              return failed( __LINE__ );
            auto second = pFight->getBNpc( 70003727 );
            if( !first || !second || first->getBNpcNameId() != 3796 || second->getBNpcNameId() != 3797 )
              return failed( __LINE__ );
            if( !first->hasFlag( Entity::EncounterAdd ) || monsterBaseExp( *first ) != 360 )
            {
              Logger::error( "Myath add level {}, flags {}, base XP {}", first->getLevel(), first->getFlags(), monsterBaseExp( *first ) );
              return failed( __LINE__ );
            }
            first->setHp( 0 );
            boss->addInRangeActor( second );
            now += 11800;
            tick();
            if( !pFight->getBNpc( 70003727 ) )
              return failed( __LINE__ );
            tick();
            if( auto cast = boss->getCurrentAction() )
            {
              if( cast->getId() != 3805 || cast->getTargetId() != second->getId() )
                return failed( __LINE__ );
              cast->execute();
              boss->setCurrentAction( nullptr );
              tick();
            }
            if( pFight->getBNpc( 70003727 ) || !second->getHateList().empty() || !pFight->getBNpc( 70003728 ) )
              return failed( __LINE__ );
            now += 7000;
            tick();
            if( auto cast = boss->getCurrentAction(); cast && cast->getId() != 3809 )
              return failed( __LINE__ );
            Logger::info( "Myath skipped a dead slime and consumed a living add without kill credit" );
          }
        }
        if( name == "tamtara" && key == "Galvanth" && !testGalvanthActions( pFight->getBNpc( 1332316 ) ) )
          return failed( __LINE__ );
        if( name == "tamtara" && key == "RitualOne" )
        {
          auto priest = pFight->getBNpc( 1334952 );
          if( !priest || priest->getMaxHp() != 516 || monsterBaseExp( *priest ) != 61 )
            return failed( __LINE__ );
          pPlayer->setPos( priest->getPos(), false );
          priest->aggro( pPlayer );
          tick();
          if( !gateMatches( "sgvf_w_lvd_b0118_2", false ) )
            return failed( __LINE__ );
          pFight->setStartTime( Common::Util::getTimeMs() - 15001 );
          tick();
          if( !pFight->isLocked() || !gateMatches( "sgvf_w_lvd_b0118_2", true ) )
            return failed( __LINE__ );
        }
        if( name == "stoneVigil" && ( key == "ChudoYudo" || key == "Koshchei" ) )
        {
          const auto seal = key == "ChudoYudo" ? "sgvf_w_lvd_b0118_r1d1" : "sgvf_w_lvd_b0118";
          const auto fire = key == "ChudoYudo" ? "sgbg_r1d1_t1_fwal1" : "sgbg_r1d1_t1_fwal1_1";
          auto boss = pFight->getBNpc( key == "ChudoYudo" ? 4000969 : 4240164 );
          if( !boss || !gateMatches( seal, false ) )
            return failed( __LINE__ );
          pPlayer->setPos( boss->getPos() + Common::Vector3{ -2.f, 0.f, 0.f }, false );
          boss->face( pPlayer->getPos() );
          boss->aggro( pPlayer );
          tick();
          if( !gateMatches( seal, false ) || !gateMatches( fire, true ) )
            return failed( __LINE__ );
          pFight->setStartTime( Common::Util::getTimeMs() - 15001 );
          tick();
          if( !pFight->isLocked() || !gateMatches( seal, true ) )
            return failed( __LINE__ );
          SimulationClock::Scope clock( now );
          pFight->onEnterRange( pPlayer );
          pPlayer->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          boss->addInRangeActor( pPlayer );
          pPlayer->addInRangeActor( boss );
          auto advance = [ & ] {
            clock.advance( 100 );
            boss->processActions();
            tick();
          };
          if( key == "ChudoYudo" )
          {
            boss->setHp( boss->getMaxHp() / 3 );
            unsigned casts = 0;
            Action::ActionPtr previous;
            for( int i = 0; i < 350; ++i )
            {
              advance();
              auto cast = boss->getCurrentAction();
              if( cast && cast != previous && cast->getId() == 903 )
              {
                const ActorCastPacket warning( *cast );
                if( std::abs( boss->getPos().x ) < 14.f || !boss->isFacingTarget( *pPlayer, 0.85f ) ||
                    !boss->hasFlag( Entity::TurningDisabled ) || cast->getCastTime() != 2500 ||
                    warning.data().Action != 903 || warning.data().CastTime != 2.2f ||
                    warning.data().Dir != boss->getRot() || cast->getActionData()->data().Omen != 0 )
                  return failed( __LINE__ );
                ++casts;
              }
              previous = cast;
            }
            if( casts != 2 || boss->hasFlag( Entity::Immobile | Entity::TurningDisabled | Entity::AutoAttackDisabled ) )
              return failed( __LINE__ );
            Logger::info( "Stone Vigil wall run, consecutive Swinge casts and recovery passed" );
          }
          else
          {
            auto wind = pFight->getBNpc( 4257042 );
            if( !wind || !wind->hasFlag( Entity::PassiveObject ) )
              return failed( __LINE__ );
            bool summoned = false, moving = false, tail = false;
            auto initial = wind->getPos();
            for( int i = 0; i < 480; ++i )
            {
              advance();
              auto cast = boss->getCurrentAction();
              if( cast && cast->getId() == 1019 && !cast->isInterrupted() )
                summoned = true;
              if( cast && cast->getId() == 1018 && !cast->isInterrupted() )
                tail = true;
              if( summoned && Common::Util::distance( initial, wind->getPos() ) > 1.f )
                moving = true;
            }
            if( summoned || moving || !tail || wind->getMaxHp() != 1837 )
              return failed( __LINE__ );
            const char* names[] = { "Bertha", "Bertha_1", "Bertha_2" };
            const uint32_t cannons[] = { 4248984, 4248991, 4248994 };
            for( size_t i = 0; i < 3; ++i )
            {
              auto gun = instance.getActiveBNpcByLayoutId( cannons[ i ] );
              if( !gun || !gun->hasFlag( Entity::PassiveObject ) || gun->hasFlag( Entity::Invisible ) ||
                  NpcSpawnPacket( *gun, *pPlayer ).data().ModelCharaId != 518 )
                return failed( __LINE__ );
              boss->setHp( boss->getMaxHp() * def.waves.at( i ).hpMax / 100 );
              advance();
              auto dragon = pFight->getBNpc( def.waves.at( i ).layouts.front() );
              if( !dragon || !dragon->isAlive() || dragon->getMaxHp() != 1837 || !dragon->hasFlag( Entity::Untargetable ) )
                return failed( __LINE__ );
              // Check both ends of each window before Snowfall can turn the visitor.
              // A folded yaw mirrors the first gun and the last dragon across the room.
              if( !gun->isFacingTarget( *dragon, 0.99f ) || !dragon->isFacingTarget( *gun, 0.99f ) )
                return failed( __LINE__ );
              dragon->addInRangeActor( pPlayer );
              pPlayer->addInRangeActor( dragon );
              // Crossing the other two thresholds during Snowfall must never
              // produce a second Isgebind or make Koshchei invulnerable.
              boss->setHp( boss->getMaxHp() / 5 );
              use( names[ ( i + 1 ) % 3 ] );
              if( !dragon->isAlive() )
                return failed( __LINE__ );
              for( int j = 0; j < 40 && !dragon->getCurrentAction(); ++j )
              {
                advance();
                if( auto cast = boss->getCurrentAction(); cast && cast->getId() == 1019 )
                  summoned = true;
              }
              moving |= summoned && Common::Util::distance( initial, wind->getPos() ) > 1.f;
              auto snow = dragon->getCurrentAction();
              if( !snow || snow->getId() != 1028 || snow->isInterrupted() ||
                  ( i < 2 && pFight->getBNpc( def.waves.at( i + 1 ).layouts.front() ) ) ||
                  boss->getInvincibilityType() != Common::InvincibilityNone )
                return failed( __LINE__ );
              use( names[ i ], true );
              if( snow->isInterrupted() || dragon->hasFlag( Entity::PassiveObject ) || !dragon->isAlive() )
                return failed( __LINE__ );
              use( names[ i ] );
              if( !dragon->isAlive() || !snow->isInterrupted() || dragon->getCurrentAction() ||
                  !dragon->hasFlag( Entity::PassiveObject ) || dragon->hateListGetHighest() )
                return failed( __LINE__ );
              use( names[ i ] );
              for( int j = 0; j < 10; ++j )
                advance();
              if( dragon->getState() != Entity::BNpcState::Retreat )
                return failed( __LINE__ );
              for( int j = 0; j < 45; ++j )
                advance();
              if( instance.getActiveBNpcByLayoutId( dragon->getLayoutId() ) || pFight->getBNpc( dragon->getLayoutId() ) )
                return failed( __LINE__ );
            }
            if( !summoned || !moving )
              return failed( __LINE__ );
            Logger::info( "Stone Vigil moving Typhoon, cannon models, wrong lanes and Snowfall interrupts passed" );
          }
          pPlayer->setInvincibilityType( Common::InvincibilityNone );
          pFight->setStatus( EncounterStatus::FAIL );
          if( !gateMatches( seal, false ) || !gateMatches( fire, true ) )
            return failed( __LINE__ );
        }
        pFight->reset();
        if( ( contentId == 29 && ( key == "Anchag" || key == "Ferdiad" ) ) || ( contentId == 30 && key == "ManxomeMolaaJaJa" ) ||
            ( contentId == 30 && key == "SlithyZoloolJa" ) || contentId == 20027 || contentId == 20013 )
        {
          const auto root = def.participants.front().layoutId;
          auto boss = pFight->getBNpc( root );
          if( !boss )
            return failed( __LINE__ );
          auto victim = makeCombatTarget( boss );
          victim->setLevel( 50 );
          equipAdventurer( *victim, {} );
          victim->resetHp();
          victim->setPos( boss->getPos() + Common::Vector3{ 2.f, 0.f, 0.f }, false );
          if( !instance.getPlayer( victim->getId() ) )
            instance.pushActor( victim );
          boss->addInRangeActor( victim );
          victim->addInRangeActor( boss );
          pFight->onEnterRange( victim );
          boss->aggro( victim );
          tick();
          if( pFight->getStatus() != EncounterStatus::ACTIVE )
            return failed( __LINE__ );
          auto cast = [&]( uint32_t id ) {
            Action::Action ability( boss, id, 0 );
            ability.setTargetId( victim->getId() );
            if( !ability.init() )
              return false;
            ability.execute();
            return true;
          };
          if( contentId == 30 && key == "SlithyZoloolJa" )
          {
            if( !cast( 3220 ) )
              return failed( __LINE__ );
            const auto effects = dungeon.standardEffects();
            auto sorted = effects;
            std::sort( sorted.begin(), sorted.end() );
            if( sorted != std::array< unsigned, 4 >{ 14, 61, 439, 621 } )
              return failed( __LINE__ );
            for( size_t i = 0; i < effects.size(); ++i )
            {
              auto flag = dungeon.standards()[ i ];
              if( !flag || flag->getLayoutId() )
                return failed( __LINE__ );
              if( effects[ i ] == 439 && ( !cast( 3219 ) || !victim->hasStatusEffect( 439 ) ) )
                return failed( __LINE__ );
              victim->setPos( flag->getPos(), false );
              tick();
              if( dungeon.standards()[ i ] || victim->hasStatusEffect( effects[ i ] ) != ( effects[ i ] != 439 ) )
                return failed( __LINE__ );
            }
            if( !cast( 3221 ) || boss->hasStatusEffect( 61 ) || !cast( 3220 ) || dungeon.standardEffects() != effects ||
                !cast( 3221 ) || !boss->hasStatusEffect( 61 ) || dungeon.standards()[ 0 ] )
              return failed( __LINE__ );
            Logger::info( "Slithy standard choices, Toad cure and retrieval passed" );
          }
          if( contentId == 29 && key == "Ferdiad" )
          {
            const auto center = pFight->getArenaCenter();
            victim->setPos( center + Common::Vector3{ 15, 0, 0 }, false );
            boss->setHp( boss->getMaxHp() * 75 / 100 );
            tick();
            const auto start = now;
            if( dungeon.wildCardRadius() != 2.f )
              return failed( __LINE__ );
            now += 5900;
            tick();
            const float radius = dungeon.wildCardRadius();
            if( radius < 8.9f || radius > 9.1f )
              return failed( __LINE__ );
            for( auto layout : def.waves.front().protectors )
            {
              auto add = pFight->getBNpc( layout );
              if( !add )
                return failed( __LINE__ );
              add->takeDamage( add->getHp(), true );
            }
            tick();
            now = start + 23800;
            tick();
            if( dungeon.wildCardRadius() != radius )
              return failed( __LINE__ );
            tick();
            resolveActionResults( 3183 );
            if( dungeon.wildCardRadius() || !victim->isAlive() )
              return failed( __LINE__ );
            Logger::info( "Wild Card grew, froze after Jesters and resolved at 24 seconds" );
          }
          if( contentId == 29 && key == "Anchag" )
          {
            auto cover = instance.getEObjByName( "sgpl_f1d7_a1_gar0" );
            if( !cover || cover->getPermissionInvisibility() || !cast( 3168 ) )
              return failed( __LINE__ );
            const auto hp = victim->getHp();
            const auto pos = cover->getPos();
            victim->setPos( pos + Common::Vector3{ 1.f, 0.f, 1.f }, false );
            for( int i = 0; i < 4; ++i )
            {
              now += i ? 900 : 2900;
              tick();
              if( victim->getHp() != hp || ( cover->getPermissionInvisibility() != 0 ) != ( i == 3 ) )
                return failed( __LINE__ );
            }
            victim->setPos( boss->getPos() + Common::Vector3{ 2.f, 0.f, 0.f }, false );
            if( !cast( 3168 ) )
              return failed( __LINE__ );
            victim->setPos( pos + Common::Vector3{ 1.f, 0.f, 1.f }, false );
            now += 2900;
            tick();
            if( victim->getHp() + 150 != hp )
            {
              Logger::error( "Exposed Yggr HP {} -> {}, max {}", hp, victim->getHp(), victim->getMaxHp() );
              return failed( __LINE__ );
            }
            Logger::info( "Anchag cover, statue depletion and exposed Yggr pulse passed" );
          }
          if( contentId == 30 && key == "ManxomeMolaaJaJa" )
          {
            victim->setHp( 1 );
            if( !cast( 3230 ) || !victim->hasStatusEffect( 210 ) )
              return failed( __LINE__ );
            tick();
            if( !victim->hasStatusEffect( 210 ) )
              return failed( __LINE__ );
            victim->resetHp();
            tick();
            if( victim->hasStatusEffect( 210 ) || !victim->isAlive() )
              return failed( __LINE__ );
            victim->setHp( 1 );
            if( !cast( 3230 ) )
              return failed( __LINE__ );
            now += 9800;
            tick();
            if( !victim->isAlive() || !victim->hasStatusEffect( 210 ) )
              return failed( __LINE__ );
            tick();
            if( victim->isAlive() || victim->hasStatusEffect( 210 ) )
              return failed( __LINE__ );
            victim->resetHp();
            Logger::info( "Soul Douse cleared at full HP and killed at deadline without healing" );
          }
          if( contentId == 20027 )
          {
            std::array< Entity::PlayerPtr, 2 > others;
            for( size_t i = 0; i < others.size(); ++i )
            {
              auto extra = Entity::make_Player();
              extra->setId( 0x10000070 + i );
              extra->setTerritoryId( instance.getGuId() );
              extra->setTerritoryTypeId( instance.getTerritoryTypeId() );
              extra->setHp( 100 );
              extra->setPos( boss->getPos() + Common::Vector3{ -4.f, 0.f, 4.f + 5.f * i }, false );
              boss->onActionHostile( extra, 5 );
              others[ i ] = extra;
            }
            boss->setHp( boss->getMaxHp() / 2 );
            tick();
            const auto warning = now;
            const auto firstSpear = def.waves.front().layouts.front();
            victim->setPos( boss->getPos() + Common::Vector3{ 7.f, 0.f, 0.f }, false );
            now += 2800;
            tick();
            if( pFight->getBNpc( firstSpear ) )
              return failed( __LINE__ );
            tick();
            for( const auto& member : { victim, others[ 0 ], others[ 1 ] } )
            {
              unsigned matches = 0;
              for( auto layout : def.waves.front().layouts )
                if( auto spear = pFight->getBNpc( layout ); spear && spear->getBNpcBaseId() == 1631 &&
                    Common::Util::distance( spear->getPos(), member->getPos() ) < 0.1f )
                  ++matches;
              if( matches != 1 )
                return failed( __LINE__ );
            }
            auto clearSpears = [ & ] {
              for( auto layout : def.waves.front().layouts )
                if( auto spear = pFight->getBNpc( layout ) )
                  spear->takeDamage( spear->getHp(), true );
              tick();
            };
            const auto firstId = pFight->getBNpc( firstSpear )->getId();
            clearSpears();
            now = warning + 44900;
            tick();
            now += 2800;
            tick();
            if( auto spear = pFight->getBNpc( firstSpear ); spear && spear->isAlive() )
              return failed( __LINE__ );
            tick();
            auto repeat = pFight->getBNpc( firstSpear );
            if( !repeat || !repeat->isAlive() || repeat->getId() == firstId )
              return failed( __LINE__ );
            clearSpears();
            now = warning + 89900;
            tick();
            boss->setHp( boss->getMaxHp() * 15 / 100 );
            now += 3000;
            tick();
            if( auto spear = pFight->getBNpc( firstSpear ); spear && spear->isAlive() )
              return failed( __LINE__ );
            Logger::info( "Urth's Fount Gungnir tracked three targets, repeated and stopped at 15 percent" );
          }
          if( contentId == 20013 )
          {
            auto orbCount = [ & ] {
              unsigned count = 0;
              for( const auto& orb : dungeon.ultimaOrbs() )
                count += orb ? 1u : 0u;
              return count;
            };
            const auto center = pFight->getArenaCenter();
            if( dungeon.ultimaDone() || dungeon.ultimaMoveAt() || orbCount() )
              return failed( __LINE__ );
            // Keep the boss and its timeline casts out of reach of the orb checks.
            boss->setFlag( Entity::AutoAttackDisabled );
            boss->setPos( center + Common::Vector3{ 0.f, 0.f, 24.f }, false );
            boss->setHp( boss->getMaxHp() * 31 / 100 );
            tick();
            if( dungeon.ultimaDone() || dungeon.ultimaMoveAt() || orbCount() )
              return failed( __LINE__ );
            boss->setHp( boss->getMaxHp() * 30 / 100 );
            tick();
            std::set< uint32_t > ids;
            for( const auto& orb : dungeon.ultimaOrbs() )
              if( orb && ( !orb->isAlive() || orb->getLayoutId() != 4391951 || !ids.insert( orb->getId() ).second ) )
                return failed( __LINE__ );
            if( ids.size() != 4 || dungeon.ultimaMoveAt() != now + 3000 || dungeon.ultimaDone() )
              return failed( __LINE__ );
            std::array< Common::Vector3, 4 > starts{};
            for( unsigned i = 0; i < 4; ++i )
              starts[ i ] = dungeon.ultimaOrbs()[ i ]->getPos();
            victim->setPos( center + Common::Vector3{ 0.f, 0.f, -20.f }, false );
            now += 3100;
            tick();
            for( unsigned i = 0; i < 4; ++i )
            {
              const auto& orb = dungeon.ultimaOrbs()[ i ];
              if( !orb || Common::Util::distance( orb->getPos(), center ) >=
                             Common::Util::distance( starts[ i ], center ) - 0.1f )
                return failed( __LINE__ );
            }
            const auto contact = dungeon.ultimaOrbs()[ 0 ]->getPos();
            victim->setPos( contact, false );
            std::array< Entity::PlayerPtr, 2 > extra;
            for( size_t i = 0; i < extra.size(); ++i )
            {
              auto player = makeCombatTarget( boss );
              player->setId( 0x10000074 + i );
              player->setLevel( 50 );
              equipAdventurer( *player, {} );
              player->resetHp();
              player->setPos( contact + Common::Vector3{ 0.f, 0.f, i ? 8.f : 2.f }, false );
              extra[ i ] = player;
            }
            victim->resetHp();
            const auto victimHp = victim->getHp(), nearHp = extra[ 0 ]->getHp(), farHp = extra[ 1 ]->getHp();
            instance.pushActor( extra[ 0 ] );
            instance.pushActor( extra[ 1 ] );
            tick();
            const auto& orbs = dungeon.ultimaOrbs();
            if( orbs[ 0 ] || orbs[ 1 ] || !orbs[ 2 ] || !orbs[ 3 ] || !orbs[ 2 ]->isAlive() ||
                !orbs[ 3 ]->isAlive() || dungeon.ultimaDone() )
              return failed( __LINE__ );
            constexpr uint32_t share = 1800;
            if( victimHp - victim->getHp() != std::min( victimHp, share ) ||
                nearHp - extra[ 0 ]->getHp() != std::min( nearHp, share ) || extra[ 1 ]->getHp() != farHp )
              return failed( __LINE__ );
            const auto remainStart = orbs[ 2 ]->getPos();
            tick();
            if( !dungeon.ultimaOrbs()[ 2 ] ||
                Common::Util::distance( remainStart, dungeon.ultimaOrbs()[ 2 ]->getPos() ) < 0.1f )
              return failed( __LINE__ );
            victim->resetHp();
            extra[ 0 ]->resetHp();
            extra[ 1 ]->resetHp();
            extra[ 1 ]->setPos( center + Common::Vector3{ 40.f, 0.f, 0.f }, false );
            now = dungeon.ultimaMoveAt() + 14000 - 100;
            tick();
            if( !dungeon.ultimaDone() || orbCount() || victim->isAlive() || extra[ 0 ]->isAlive() ||
                extra[ 1 ]->getHp() != farHp || instance.getActiveBNpcByLayoutId( 4391951 ) )
              return failed( __LINE__ );
            victim->resetHp();
            extra[ 0 ]->resetHp();
            extra[ 1 ]->resetHp();
            pFight->setStatus( EncounterStatus::FAIL );
            // resetHp alone leaves the wiped players flagged dead and immune to damage.
            victim->setStatus( Common::ActorStatus::Idle );
            extra[ 0 ]->setStatus( Common::ActorStatus::Idle );
            auto restartUltima = [ & ] {
              pFight->reset();
              tick();
              if( dungeon.ultimaDone() || orbCount() || instance.getActiveBNpcByLayoutId( 4391951 ) )
                return false;
              boss = pFight->getBNpc( root );
              if( !boss )
                return false;
              boss->setFlag( Entity::AutoAttackDisabled );
              boss->setPos( center + Common::Vector3{ 0.f, 0.f, 24.f }, false );
              victim->setPos( boss->getPos() + Common::Vector3{ 2.f, 0.f, 0.f }, false );
              boss->addInRangeActor( victim );
              victim->addInRangeActor( boss );
              pFight->onEnterRange( victim );
              boss->aggro( victim );
              tick();
              if( pFight->getStatus() != EncounterStatus::ACTIVE )
                return false;
              boss->setHp( boss->getMaxHp() * 30 / 100 );
              tick();
              if( dungeon.ultimaDone() || dungeon.ultimaWave() != 1 || orbCount() != 4 )
                return false;
              return true;
            };
            if( !restartUltima() )
              return failed( __LINE__ );
            pFight->setStatus( EncounterStatus::FAIL );
            tick();
            if( dungeon.ultimaDone() || orbCount() || instance.getActiveBNpcByLayoutId( 4391951 ) )
              return failed( __LINE__ );
            if( !restartUltima() )
              return failed( __LINE__ );
            const auto safe = center + Common::Vector3{ 0.f, 0.f, -20.f };
            auto moveParty = [ & ] {
              for( const auto& member : { victim, extra[ 0 ], extra[ 1 ] } )
              {
                member->setStatus( Common::ActorStatus::Idle );
                member->resetHp();
                member->setPos( safe, false );
              }
            };
            auto shipsAt = [ & ]( const std::vector< const char* >& names, int timeline ) {
              for( auto name : names )
                if( auto ship = instance.getEObjByName( name ); !ship || ship->getState() != timeline )
                  return false;
              return true;
            };
            auto soakWave = [ & ]( unsigned wave, bool final ) {
              const unsigned pairs = wave + 1;
              if( dungeon.ultimaDone() || dungeon.ultimaWave() != wave || orbCount() != pairs * 2 )
                return false;
              for( unsigned pair = 0; pair < pairs; ++pair )
              {
                const unsigned index = pair * 2 + 1;
                auto orb = dungeon.ultimaOrbs()[ index ];
                if( !orb )
                  return false;
                const auto position = orb->getPos();
                for( const auto& member : { victim, extra[ 0 ], extra[ 1 ] } )
                {
                  member->setStatus( Common::ActorStatus::Idle );
                  member->resetHp();
                  member->setPos( position, false );
                }
                tick();
                if( dungeon.ultimaOrbs()[ pair * 2 ] || dungeon.ultimaOrbs()[ pair * 2 + 1 ] )
                  return false;
                if( dungeon.ultimaDone() != ( final && pair + 1 == pairs ) )
                  return false;
              }
              return true;
            };
            auto airshipTransition = [ & ]( unsigned nextWave, const std::vector< const char* >& ships ) {
              const auto clearedAt = now;
              moveParty();
              if( dungeon.ultimaDone() || orbCount() )
                return failed( __LINE__ );
              now = clearedAt + 4000 - 100;
              tick();
              if( !shipsAt( ships, 15 ) || dungeon.ultimaDone() || orbCount() )
                return failed( __LINE__ );
              const auto first = instance.getEObjByName( ships.front() );
              extra[ 0 ]->setPos( first->getPos(), false );
              extra[ 1 ]->setPos( center + Common::Vector3{ 40.f, 0.f, 0.f }, false );
              if( nextWave == 3 )
                victim->setPos( center, false );
              now = clearedAt + 19000 - 200;
              tick();
              if( first->getAnimation() == 26 || !shipsAt( ships, 15 ) )
                return failed( __LINE__ );
              tick();
              resolveActionResults( 1515 );
              Logger::info( "Freefire before wave {} animation {} HP safe {}/{} at impact {}/{} outside {}/{}",
                            nextWave, first->getAnimation(), victim->getHp(), victimHp,
                            extra[ 0 ]->getHp(), nearHp, extra[ 1 ]->getHp(), farHp );
              if( first->getAnimation() != 26 || dungeon.ultimaDone() || orbCount() ||
                  victim->getHp() >= victimHp || !victim->isAlive() ||
                  nearHp - extra[ 0 ]->getHp() <= victimHp - victim->getHp() || extra[ 1 ]->getHp() != farHp )
                return failed( __LINE__ );
              moveParty();
              // A second Freefire at the crash would kill the revived player under the ship.
              extra[ 0 ]->setPos( first->getPos(), false );
              now = clearedAt + 21000 - 100;
              tick();
              resolveActionResults( 1515 );
              if( !shipsAt( ships, 16 ) || dungeon.ultimaDone() || orbCount() || !extra[ 0 ]->isAlive() )
                return failed( __LINE__ );
              moveParty();
              now = clearedAt + 25000 - 100;
              tick();
              if( !shipsAt( ships, 17 ) || dungeon.ultimaDone() )
                return failed( __LINE__ );
              now = clearedAt + 28000 - 100;
              tick();
              if( dungeon.ultimaDone() || dungeon.ultimaWave() != nextWave ||
                  orbCount() != ( nextWave + 1 ) * 2 )
                return failed( __LINE__ );
              return true;
            };
            if( !soakWave( 1, false ) ||
                !airshipTransition( 2, { "unknown_0", "unknown_1" } ) || !soakWave( 2, false ) ||
                !airshipTransition( 3, { "unknown_2", "unknown_3", "unknown_4", "unknown_5" } ) ||
                !soakWave( 3, true ) )
              return failed( __LINE__ );
            if( !dungeon.ultimaDone() || orbCount() || instance.getActiveBNpcByLayoutId( 4391951 ) ||
                !victim->isAlive() || !extra[ 0 ]->isAlive() || !extra[ 1 ]->isAlive() )
              return failed( __LINE__ );
            instance.removeActor( extra[ 0 ] );
            instance.removeActor( extra[ 1 ] );
            Logger::info( "Ultima shared hits, arena-only wipe, reset and three-wave pair soaks passed" );
          }
          if( pFight->getStatus() == EncounterStatus::ACTIVE )
            pFight->setStatus( EncounterStatus::FAIL );
          instance.removeActor( victim );
          pFight->reset();
          tick();
          if( contentId == 29 && key == "Anchag" && instance.getEObjByName( "sgpl_f1d7_a1_gar0" )->getPermissionInvisibility() )
            return failed( __LINE__ );
        }
        if( contentId == 26 && ( key == "DamagedAdjudicator" || key == "SabotenderEmperatriz" || key == "VicegerentToTheWarden" ) )
        {
          const auto layout = key == "DamagedAdjudicator" ? 4893332 : key == "SabotenderEmperatriz" ? 4893336 : 4893337;
          auto boss = pFight->getBNpc( layout );
          if( !boss )
            return failed( __LINE__ );
          pPlayer->setPos( boss->getPos(), false );
          pPlayer->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          if( !instance.getPlayer( pPlayer->getId() ) )
            instance.pushActor( pPlayer );
          pFight->onEnterRange( pPlayer );
          boss->aggro( pPlayer );
          tick();
          const auto start = pFight->getStartTime();
          pFight->update( start + 500 );
          if( layout == 4893332 )
          {
            auto head = pFight->getBNpc( 70002601 );
            auto core = pFight->getBNpc( 70002602 );
            if( !head || !core || head->getPartParentId() != boss->getId() || core->getPartParentId() != boss->getId() ||
                !pFight->isPriorityTarget( *core ) || pFight->isPriorityTarget( *head ) )
              return failed( __LINE__ );
            head->takeDamage( head->getHp(), false, pPlayer->getId() );
            pFight->update( start + 1000 );
            if( boss->getHp() != 339166 || pFight->getBNpc( 70002604 ) )
              return failed( __LINE__ );
            core->takeDamage( core->getHp(), false, pPlayer->getId() );
            pFight->update( start + 1200 );
            if( boss->getHp() != 220457 || !pFight->getBNpc( 70002604 ) || !boss->hasFlag( Entity::Untargetable ) )
              return failed( __LINE__ );
            // An arriving client must not see the body while it is broken.
            if( pPlayer->hasSpawnedActor( boss->getId() ) )
              boss->despawn( pPlayer );
            boss->spawn( pPlayer );
            if( pPlayer->hasSpawnedActor( boss->getId() ) )
              return failed( __LINE__ );
          }
          else if( layout == 4893336 )
          {
            pFight->update( start + 12500 );
            auto cast = boss->getCurrentAction();
            if( !cast || cast->getId() != 3105 )
              return failed( __LINE__ );
            boss->takeDamage( boss->getMaxHp() / 20 - 1, false, pPlayer->getId() );
            pFight->update( start + 12700 );
            if( cast->isInterrupted() || boss->getCurrentAction() != cast )
              return failed( __LINE__ );
            boss->takeDamage( 1, false, pPlayer->getId() );
            pFight->update( start + 12900 );
            if( !cast->isInterrupted() || boss->getCurrentAction() == cast )
              return failed( __LINE__ );
          }
          else
          {
            pPlayer->setPos( pFight->getPos(), false );
            pFight->update( start + 23000 );
            pFight->update( start + 27000 );
            auto curse = pPlayer->getStatusEffectById( 602 );
            if( !curse || curse->getParam() != 1 )
              return failed( __LINE__ );
            curse->setParam( 3 );
            pFight->update( start + 27300 );
            if( pPlayer->hasStatusEffect( 603 ) )
              return failed( __LINE__ );
            pFight->update( start + 46700 );
            // Second wave is perpendicular and offset two yalms.
            pPlayer->setPos( pFight->getPos() + Common::Vector3{ 2, 0, 0 }, false );
            pFight->update( start + 50700 );
            pFight->update( start + 51000 );
            if( pPlayer->hasStatusEffect( 602 ) || !pPlayer->hasStatusEffect( 603 ) ||
                Common::Util::distance( pPlayer->getPos(), pFight->getPos() ) < 18.f )
              return failed( __LINE__ );
          }
          pFight->setStatus( EncounterStatus::FAIL );
          pPlayer->setInvincibilityType( Common::InvincibilityNone );
          if( !pFight->getBNpc( layout ) || pFight->getBNpc( 70002604 ) || pFight->getBNpc( 70002610 ) ||
              pFight->getBNpc( 70002620 ) || pPlayer->hasStatusEffect( 602 ) || pPlayer->hasStatusEffect( 603 ) )
            return failed( __LINE__ );
          Logger::info( "Qarn Hard {} mechanic and wipe reset passed", key );
        }
        if( contentId == 27 && ( key == "Wandil" || key == "Yeti" || key == "Fenrir" ) )
        {
          const auto layout = key == "Wandil" ? 70002712 : key == "Yeti" ? 70002727 : 70002743;
          auto boss = pFight->getBNpc( layout );
          if( !boss )
            return failed( __LINE__ );
          pPlayer->setPos( boss->getPos() + Common::Vector3{ 3.f, 0.f, 0.f }, false );
          pPlayer->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          if( !instance.getPlayer( pPlayer->getId() ) )
            instance.pushActor( pPlayer );
          pFight->onEnterRange( pPlayer );
          boss->aggro( pPlayer );
          tick();
          if( pFight->getStatus() != EncounterStatus::ACTIVE )
            return failed( __LINE__ );
          const auto start = pFight->getStartTime();
          // Advance the encounter clock and release completed cast slots.
          // PartyTests exercises the full action and movement pipeline.
          if( key == "Wandil" )
          {
            pFight->update( start + 8400 );
            boss->setCurrentAction( nullptr );
            pFight->update( start + 10400 );
            pFight->update( start + 15300 );
            if( pPlayer->hasStatusEffect( 606 ) || !pFight->getBNpc( 70002707 ) )
              return failed( __LINE__ );
            pFight->update( start + 15400 );
            if( !pPlayer->hasStatusEffect( 606 ) )
              return failed( __LINE__ );
          }
          else if( key == "Yeti" )
          {
            pFight->update( start + 9200 );
            auto cutter = pFight->getBNpc( 70002719 );
            if( !cutter || cutter->getMaxHp() != 2500 || !boss->getCurrentAction() )
              return failed( __LINE__ );
            boss->setCurrentAction( nullptr );
            pFight->update( start + 12200 );
            auto ball = pFight->getBNpc( 70002744 );
            if( !ball || ball->getHp() != 5556 || pFight->getBNpc( 70002719 ) )
              return failed( __LINE__ );
            auto hp = boss->getHp();
            ball->takeDamage( 1, false, pPlayer->getId() );
            pFight->update( start + 12400 );
            if( boss->getHp() + 2084 != hp || pFight->getBNpc( 70002744 ) )
              return failed( __LINE__ );
          }
          else
          {
            for( auto ms : { 7800, 13800, 24200, 26300 } )
            {
              boss->setCurrentAction( nullptr );
              pFight->update( start + ms );
            }
            auto ice = pFight->getBNpc( 70002736 );
            if( !ice || ice->getMaxHp() != 2778 || !ice->hasFlag( Entity::Untargetable ) )
              return failed( __LINE__ );
            auto path = ice->getPos() - boss->getPos();
            if( !pFight->behindIcicle( boss->getPos() + path * 1.4f ) ||
                pFight->behindIcicle( boss->getPos() + path * 0.6f ) ||
                pFight->behindIcicle( boss->getPos() + Common::Vector3{ path.z, 0.f, -path.x } ) )
              return failed( __LINE__ );
          }
          pFight->setStatus( EncounterStatus::FAIL );
          pPlayer->setInvincibilityType( Common::InvincibilityNone );
          if( pPlayer->hasStatusEffect( 606 ) || pFight->getBNpc( 70002707 ) || pFight->getBNpc( 70002744 ) ||
              pFight->getBNpc( 70002736 ) || !pFight->getBNpc( layout ) )
            return failed( __LINE__ );
        }
        if( contentId == 25 )
        {
          const auto layout = key == "Gorynich" ? 9250003 : key == "CucaFera" ? 9250002 : 9250001;
          auto boss = pFight->getBNpc( layout );
          if( !boss || pFight->getBNpc( 9250004 ) )
            return failed( __LINE__ );
          pPlayer->setPos( boss->getPos(), false );
          pPlayer->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          if( !instance.getPlayer( pPlayer->getId() ) )
            instance.pushActor( pPlayer );
          pFight->onEnterRange( pPlayer );
          boss->aggro( pPlayer );
          tick();
          if( pFight->getStatus() != EncounterStatus::ACTIVE )
            return failed( __LINE__ );
          const auto start = pFight->getStartTime();
          if( layout == 9250003 )
          {
            pFight->update( start + 26000 );
            auto heir = pFight->getBNpc( 9250011 );
            if( !heir || boss->hasStatusEffect( 443 ) )
              return failed( __LINE__ );
            heir->setPos( boss->getPos(), false );
            heir->takeDamage( 1527, false );
            pFight->update( start + 26200 );
            if( !boss->hasStatusEffect( 443 ) || !boss->hasStatusEffect( 8 ) )
              return failed( __LINE__ );
          }
          else if( layout == 9250002 )
          {
            auto gun = pFight->getBNpc( 9250030 );
            if( !gun || pFight->fireBertha( 0, *pPlayer ) || !boss->hasStatusEffect( 350 ) )
              return failed( __LINE__ );
            pPlayer->setPos( gun->getPos(), false );
            pFight->update( start + 18200 );
            auto stomp = boss->getCurrentAction();
            if( !stomp || stomp->getId() != 2299 || !pFight->fireBertha( 0, *pPlayer ) ||
                !stomp->isInterrupted() || pFight->fireBertha( 0, *pPlayer ) )
              return failed( __LINE__ );
            pFight->update( start + 21900 );
            const auto before = boss->getHp();
            if( !pFight->fireBertha( 0, *pPlayer ) || boss->getHp() + 3000 != before )
              return failed( __LINE__ );
            pFight->update( start + 25600 );
            auto hp = boss->getHp();
            auto old = pPlayer->getHp();
            pPlayer->setInvincibilityType( Common::InvincibilityStayAlive );
            auto barrier = StatusEffect::make_StatusEffect( 529, boss, boss, 6000, 3000 );
            boss->addStatusEffect( barrier );
            if( !pFight->fireBertha( 0, *pPlayer ) || boss->getHp() != hp || pPlayer->getHp() != 1 )
              return failed( __LINE__ );
            pPlayer->setHp( old );
            boss->removeSingleStatusEffectById( 529 );
            for( unsigned i = 0; i < 4; ++i )
            {
              auto knight = pFight->getBNpc( 9250040 + i );
              if( !knight || knight->getMaxHp() != 40892 || knight->getHp() >= 40892 )
                return failed( __LINE__ );
              knight->takeDamage( knight->getHp(), false );
            }
            pFight->update( start + 29500 );
            auto wipe = boss->getCurrentAction();
            if( !wipe || wipe->getId() != 2299 || pFight->fireBertha( 0, *pPlayer ) )
              return failed( __LINE__ );
          }
          else
          {
            boss->takeDamage( boss->getHp(), false );
            pFight->update( start + 4000 );
            auto twin = pFight->getBNpc( 9250004 );
            if( !twin || twin->getMaxHp() != 47670 || pFight->getStatus() != EncounterStatus::ACTIVE )
              return failed( __LINE__ );
          }
          pFight->setStatus( EncounterStatus::FAIL );
          pPlayer->setInvincibilityType( Common::InvincibilityNone );
          if( pFight->getBNpc( 9250011 ) || pFight->getBNpc( 9250004 ) || !pFight->getBNpc( layout ) ||
              pFight->getBNpc( layout )->hasStatusEffect( 529 ) || pFight->getBNpc( layout )->hasStatusEffect( 443 ) )
            return failed( __LINE__ );
        }
        if( contentId == 24 )
        {
          // Exercise the failure paths separately from the successful party runs.
          auto boss = pFight->getBNpc( key == "Liavinne" ? 4746722 : key == "SpareBody" ? 4752990 : 4753366 );
          if( !boss )
            return failed( __LINE__ );
          pPlayer->setPos( boss->getPos(), false );
          pPlayer->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          if( !instance.getPlayer( pPlayer->getId() ) )
            instance.pushActor( pPlayer );
          pFight->onEnterRange( pPlayer );
          boss->aggro( pPlayer );
          tick();
          if( pFight->getStatus() != EncounterStatus::ACTIVE )
            return failed( __LINE__ );
          const auto start = pFight->getStartTime();
          if( key == "Liavinne" )
          {
            pFight->update( start + 11000 );
            auto man = pFight->getBNpc( 4752747 );
            if( !man || man->getMaxHp() != 777 || pPlayer->hasStatusEffect( 202 ) )
              return failed( __LINE__ );
            man->takeDamage( man->getHp(), false );
            pFight->update( start + 11300 );
            if( !pPlayer->hasStatusEffect( 202 ) )
              return failed( __LINE__ );
          }
          else if( key == "SpareBody" )
          {
            auto paiyo = pFight->getBNpc( 4752989 );
            if( !paiyo || paiyo->getMaxHp() != 5556 )
              return failed( __LINE__ );
            // Ignore the first four spirits. Make sure a fifth lethal
            // impact gives Black Nebula and leaves a fresh NPC on reset.
            pPlayer->setPos( { 88.f, 22.1f, -64.f }, false );
            for( unsigned ms = 9200; ms <= 23000; ms += 200 )
              pFight->update( start + ms );
            if( !paiyo->isAlive() || paiyo->getHp() == 5556 || !boss->hasStatusEffect( 443 ) )
              return failed( __LINE__ );
            if( auto pending = boss->getCurrentAction() )
            {
              pending->interrupt();
              boss->setCurrentAction( nullptr );
            }
            paiyo->takeDamage( paiyo->getHp(), false );
            pFight->update( start + 23500 );
            auto nebula = boss->getCurrentAction();
            if( !nebula || nebula->getId() != 2398 || nebula->getCastTime() != 2500 )
              return failed( __LINE__ );
            nebula->execute();
            boss->setCurrentAction( nullptr );
            pFight->update( start + 26200 );
            if( pFight->getStatus() != EncounterStatus::IDLE || !pFight->getBNpc( 4752989 ) ||
                pFight->getBNpc( 4752989 )->getHp() != 5556 || pFight->getBNpc( 4753174 ) )
              return failed( __LINE__ );
          }
          else
          {
            auto edda = pFight->getBNpc( 4753365 );
            if( !edda || edda->getMaxHp() != 4000 || !edda->hasFlag( Entity::Untargetable ) )
              return failed( __LINE__ );
            edda->takeDamage( 4000, false );
            pFight->update( start + 27000 );
            if( !edda->isAlive() || !pFight->getBNpc( 4753801 ) || pFight->getStatus() != EncounterStatus::ACTIVE )
              return failed( __LINE__ );
          }
          if( pFight->getStatus() == EncounterStatus::ACTIVE )
            pFight->setStatus( EncounterStatus::FAIL );
          pPlayer->setInvincibilityType( Common::InvincibilityNone );
          if( pPlayer->hasStatusEffect( 202 ) || pFight->getBNpc( 4752747 ) || pFight->getBNpc( 4753801 ) )
            return failed( __LINE__ );
        }
        if( name == "tamtara" && key == "RitualOne" &&
            ( !gateMatches( "sgvf_w_lvd_b0118_2", false ) || !gateMatches( "sgvf_w_lvd_b0118", true ) ) )
          return failed( __LINE__ );
        auto defeat = [ & ]( uint32_t layout ) {
          auto pNpc = pFight->getBNpc( layout );
          if( layout == 4253686 && contentId == 10011 && pNpc && pNpc->isAlive() &&
              pNpc->getInvincibilityType() == Common::InvincibilityIgnoreDamage && !pFight->isPriorityTarget( *pNpc ) )
            return; // Shadow Eye remains alive until Shadowclaw dies.
          if( !pNpc || !pNpc->isAlive() || pNpc->getInvincibilityType() == Common::InvincibilityIgnoreDamage )
            throw std::runtime_error( "Unkillable layout " + std::to_string( layout ) );
          if( name == "tamtara" && pNpc->getBNpcNameId() == 455 )
          {
            Action::Action buff( pNpc, 430, 0 );
            buff.setTargetId( pNpc->getId() );
            if( !buff.init() || buff.getCastTime() != 1500 || buff.getDisplayedCastTime() != 1200 || pNpc->getAutoAttackId() != 870 ||
                pNpc->getMaxHp() != 4128 || monsterBaseExp( *pNpc ) != 770 )
              throw std::runtime_error( "Invalid Void Soulcounter" );
            // ActionIntegrityTask only resolves effects with a player in range.
            pNpc->addInRangeActor( pPlayer );
            buff.buildActionResults();
            resolveActionResults();
            pNpc->removeInRangeActor( *pPlayer );
            if( !pNpc->hasStatusEffect( 208 ) )
              throw std::runtime_error( "Missing Enthunder" );
          }
          if( name == "tamtara" && pNpc->getBNpcNameId() == 109 &&
              ( pNpc->getAutoAttackId() || pNpc->getCombatRange() != 20.f ||
                pNpc->getMaxHp() != 577 || monsterBaseExp( *pNpc ) != 386 ) )
            throw std::runtime_error( "Invalid gravedigger" );
          if( key == "Kottos" && layout == 2790179 )
          {
            auto deathPos = pNpc->getPos() + Common::Vector3{ 2.f, 0.f, -4.f };
            pNpc->setPos( deathPos, false );
            pNpc->takeDamage( pNpc->getHp(), false );
            auto drop = instance.getEObjByName( "Tinykey_1" );
            if( !drop || drop->getPermissionInvisibility() || drop->getInstanceId() != 2790239 ||
                Common::Util::distance( deathPos, drop->getPos() ) > 0.01f )
              throw std::runtime_error( "Missing Kottos key at death position" );
          }
          else if( name == "copperbell" || name == "totorak" || name == "haukke" || name == "brayflox" )
          {
            // Exercise the damage gate instead of bypassing immunity via setHp.
            const auto strikes = ( pNpc->getHp() + 49u ) / 50u;
            for( uint32_t strike = 0; pNpc->isAlive() && strike < strikes; ++strike )
              pNpc->takeDamage( 50, false );
            if( pNpc->isAlive() )
              throw std::runtime_error( name + " enemy ignored damage " + std::to_string( layout ) );
          }
          else
            pNpc->setHp( 0 );
        };
        for( const auto& npc : def.participants )
        {
          const bool openingViolet = key == "Pelican" && ( npc.layoutId == 3992822 || npc.layoutId == 4127147 );
          auto actor = pFight->getBNpc( npc.layoutId );
          if( ( !npc.timelineOnly || npc.layoutId == 4312326 || openingViolet ) != static_cast< bool >( actor ) )
            return failed( __LINE__ );
          if( ( openingViolet || npc.layoutId == 4102269 ) &&
              ( !actor || actor->getBNpcBaseId() != 425 || actor->getMaxHp() != 702 ) )
            return failed( __LINE__ );
        }
        auto dodgeSlam = [ & ]( const Entity::BNpcPtr& boss, uint32_t action, uint32_t castMs ) {
          if( !boss || boss->hateListGetHighest() != pPlayer )
            return false;
          pPlayer->addInRangeActor( boss );
          pPlayer->setPos( boss->getPos() + Common::Vector3{ 2.f, 0.f, 0.f }, false );
          for( int i = 0; i < 80 && !boss->getCurrentAction(); ++i )
            tick();
          auto cast = boss->getCurrentAction();
          if( !cast || cast->getId() != action || cast->getCastTime() != castMs || !cast->isAreaAttack() )
            return false;
          const auto hp = pPlayer->getHp();
          pPlayer->setPos( boss->getPos() + Common::Vector3{ -12.f, 0.f, 0.f }, false );
          now += castMs;
          cast->execute();
          boss->setCurrentAction( nullptr );
          tick();
          return hp && pPlayer->getHp() == hp;
        };
        if( name == "copperbell" && key == "Ire" )
        {
          constexpr uint32_t root = 2790250, cap = 4086971, quencher = 4086973;
          const auto center = pFight->getBNpc( root )->getPos();
          const auto& wave = def.waves.front();
          if( pFight->getBNpc( root )->getMaxHp() != 184500 || def.waves.size() != 3 )
            return failed( __LINE__ );
          for( const auto& entry : def.waves )
            if( entry.fuseMs != 12500 )
              return failed( __LINE__ );
          auto slimes = [ & ] {
            std::vector< Entity::BNpcPtr > result;
            for( const auto& [ id, actor ] : instance.getBNpcs() )
              if( actor->getBNpcNameId() == 554 && actor->isAlive() )
                result.push_back( actor );
            return result;
          };
          auto pull = [ & ] {
            auto boss = pFight->getBNpc( root );
            pPlayer->setPos( center, false );
            pFight->onEnterRange( pPlayer );
            boss->aggro( pPlayer );
            boss->takeDamage( boss->getHp(), false );
            tick();
            if( !boss->isAlive() || !pFight->getAvailableDevice() )
              return false;
            if( !pFight->isLocked() )
              pFight->onLockout();
            return true;
          };
          auto detonate = [ & ]( const Common::Vector3& pos ) {
            if( !pFight->getAvailableDevice() )
              return false;
            use( wave.device );
            auto bomb = pFight->getBNpc( cap );
            if( !bomb || !bomb->isAlive() || bomb->getMaxHp() != 738 || !bomb->hateListGetHighest() ||
                pFight->getAvailableDevice() || pFight->activateDevice( wave.device ) )
              return false;
            if( auto add = pFight->getBNpc( quencher ); add && add->isAlive() )
            {
              if( !pFight->isPriorityTarget( *add ) || add->getMaxHp() != 110 ||
                  add->hateListGetHighest() != bomb || !add->isHostile( *bomb ) )
                return false;
              add->takeDamage( add->getHp(), false );
            }
            bomb->setPos( pos, false );
            tick();
            now += wave.fuseMs;
            tick();
            auto cast = bomb->getCurrentAction();
            if( !cast || cast->getId() != wave.detonationAction || cast->getCastTime() != 3000 )
              return false;
            cast->execute();
            bomb->setCurrentAction( nullptr );
            tick();
            return !pFight->getBNpc( cap );
          };
          const auto missPosition = center + Common::Vector3{ 15.f, 0.f, 0.f };
          if( !pull() || !detonate( missPosition ) || slimes().size() != 1 || !detonate( center ) || slimes().size() != 2 )
            return failed( __LINE__ );
          // Destroying the cap leaves a live quencher and permits another try.
          use( wave.device );
          auto bomb = pFight->getBNpc( cap );
          auto add = pFight->getBNpc( quencher );
          if( !bomb || !add || bomb->getMaxHp() != 738 || add->getMaxHp() != 110 ||
              add->hateListGetHighest() != bomb )
            return failed( __LINE__ );
          bomb->takeDamage( bomb->getHp(), false );
          tick();
          if( !pFight->getAvailableDevice() || add->hateListHasActor( bomb ) )
            return failed( __LINE__ );
          auto missed = slimes().front();
          missed->setPos( missPosition, false );
          if( !detonate( center ) || slimes().size() != 3 || !missed->isAlive() ||
              missed->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
            return failed( __LINE__ );
          // A missed piece remains independently splittable on later uses.
          if( !detonate( center ) || slimes().size() != 5 || !pFight->getAvailableDevice() ||
              !detonate( missPosition ) || slimes().size() != 6 || !detonate( missPosition ) || slimes().size() != 8 )
            return failed( __LINE__ );
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          if( slimes().size() != 1 || pFight->getBNpc( cap ) || pFight->getBNpc( quencher ) || !pull() )
            return failed( __LINE__ );
          for( size_t count : { 2, 4, 8 } )
          {
            const uint32_t maxHp = count == 2 ? 147600 : count == 4 ? 110700 : 110;
            if( !detonate( center ) || slimes().size() != count )
              return failed( __LINE__ );
            for( const auto& piece : slimes() )
            {
              if( piece->getBoundEncounterId() != pFight->getId() || piece->hateListGetHighest() != pPlayer ||
                  Common::Util::distance( piece->getPos(), center ) > 4.f ||
                  piece->getMaxHp() != maxHp ||
                  ( piece->getInvincibilityType() == Common::InvincibilityNone ) != ( count == 8 ) )
                return failed( __LINE__ );
            }
          }
          if( pFight->getAvailableDevice() )
            return failed( __LINE__ );
          auto final = slimes();
          uint32_t ireExp = 0;
          for( const auto& piece : final )
          {
            if( pFight->getStatus() != EncounterStatus::ACTIVE )
              return failed( __LINE__ );
            if( ireExp )
              return failed( __LINE__ );
            ireExp += monsterBaseExp( *piece );
            piece->takeDamage( piece->getHp(), false );
            tick();
          }
          if( pFight->getStatus() != EncounterStatus::SUCCESS || ireExp != 2381 )
            return failed( __LINE__ );
          Logger::info( "Copperbell Ire misses, replacement caps, mixed sizes, wipe and eight final kills passed" );
          continue;
        }
        if( name == "copperbell" && key == "Gyges" )
        {
          auto east = instance.getEObjByName( "unknown_3" );
          auto west = instance.getEObjByName( "unknown_4" );
          SimulationClock::Scope clock( now );
          auto startBreach = [ & ]( uint64_t elapsed ) {
            auto boss = pFight->getBNpc( 2790304 );
            pPlayer->setPos( boss->getPos(), false );
            boss->aggro( pPlayer );
            tick();
            // Enter and run StateCombat before the scripted path takes over.
            // Skipping the AI ticks hides the combat exit that clears enmity.
            boss->update( now );
            boss->update( now += 100 );
            clock.advance( elapsed );
            boss->setHp( boss->getMaxHp() * 4 / 5 );
            tick();
            return boss;
          };
          auto strikes = [ & ]( const Entity::BNpcPtr& attacker, const Entity::EventObjectPtr& wall ) {
            if( !attacker || !attacker->getController() )
              return false;
            auto& path = attacker->getController()->getPath();
            if( path.m_serverPathId != ( attacker->getLayoutId() == 2790304 ? 85001001 : 85001002 ) )
              return false;
            for( int i = 0; i < 180 && path.m_active; ++i )
            {
              attacker->update( now += 100 );
              instance.getNaviProvider()->update( 0.1f );
              tick();
            }
            const auto distance = Common::Util::distance( attacker->getPos(), wall->getPos() );
            if( path.m_active || distance > 8.f )
            {
              Logger::error( "Copperbell actor {} ended {} from its wall", attacker->getLayoutId(), distance );
              return false;
            }
            const bool firstWall = wall == east;
            const auto rock = pFight->getBNpc( firstWall ? 3445126 : 3445130 );
            if( !rock || rock->getMaxHp() != ( firstWall ? 182u : 840u ) )
              return false;
            // The first wall takes two swings and a slam. A lone servant takes much longer.
            const auto start = now;
            while( wall->isCollisionEnabled() && now - start < 110000 )
            {
              tick();
              if( !firstWall && now - start == 10000 &&
                  ( !wall->isCollisionEnabled() || rock->getHp() >= rock->getMaxHp() ) )
                return false;
            }
            const auto elapsed = now - start;
            return !wall->isCollisionEnabled() &&
                   ( firstWall ? elapsed >= 5500 && elapsed <= 9000 : elapsed >= 30000 );
          };
          auto boss = startBreach( 12000 );
          if( boss->getMaxHp() != 11955 )
            return failed( __LINE__ );
          auto rock = pFight->getBNpc( 3445126 );
          if( !rock || boss->getCanSwapTarget() || !east->isCollisionEnabled() ||
              pFight->getBNpc( 2790304 ) != boss || boss->hateListGetHighest() != pPlayer ||
              boss->getTargetId() != rock->getId() || pFight->isLocked() )
            return failed( __LINE__ );
          clock.advance( 3000 );
          tick();
          if( !pFight->isLocked() || !gateMatches( "sgvf_w_lvd_b0118_2", true ) ||
              pFight->getBNpc( 2790304 ) != boss || boss->hateListGetHighest() != pPlayer )
            return failed( __LINE__ );
          if( !strikes( boss, east ) || boss->getTargetId() != pPlayer->getId() ||
              pFight->getBNpc( 2790304 ) != boss || !pFight->isLocked() )
            return failed( __LINE__ );
          Logger::info( "Gyges retained enmity through the 15-second seal and returned to his target after the breach" );
          auto servant = pFight->getBNpc( 3632936 );
          if( !servant || servant->getMaxHp() != 738 || pFight->getBNpc( 3445126 ) || !boss->getCanSwapTarget() ||
              east->isCollisionEnabled() || east->getAnimation() != 8 || !west->isCollisionEnabled() ||
              !pFight->getBNpc( 3445130 ) )
            return failed( __LINE__ );
          if( !pFight->isPriorityTarget( *servant ) )
            return failed( __LINE__ );
          defeat( 3632936 );
          const auto intercepted = now;
          boss->setHp( boss->getMaxHp() * 55 / 100 );
          if( !dodgeSlam( boss, 692, 4000 ) )
            return failed( __LINE__ );
          now = intercepted + 15000;
          tick();
          if( west->getAnimation() != 1 || pFight->getBNpc( 3632937 ) )
            return failed( __LINE__ );
          now += 10000;
          tick();
          defeat( 3632937 );
          now += 25000;
          tick();
          auto replacement = pFight->getBNpc( 3632936 );
          if( !replacement || replacement == servant || !replacement->isAlive() || west->getAnimation() != 1 )
            return failed( __LINE__ );
          pFight->setStatus( EncounterStatus::FAIL );
          tick();
          if( !east->isCollisionEnabled() || east->getAnimation() != 1 || pFight->getBNpc( 3445130 ) ||
              !gateMatches( "sgvf_w_lvd_b0118_2", false ) )
            return failed( __LINE__ );
          auto retry = startBreach( 16000 );
          if( !pFight->isLocked() || !strikes( retry, east ) || !strikes( pFight->getBNpc( 3632936 ), west ) )
            return failed( __LINE__ );
          if( west->isCollisionEnabled() || west->getAnimation() != 8 || !pFight->getBNpc( 3632936 ) )
            return failed( __LINE__ );
          now += 13000;
          tick();
          auto reinforcement = pFight->getBNpc( 3632937 );
          if( !reinforcement || reinforcement->getMaxHp() != 738 || !reinforcement->getCanSwapTarget() ||
              !reinforcement->hateListGetHighest() )
            return failed( __LINE__ );
          defeat( 2790304 );
          tick();
          if( pFight->getStatus() != EncounterStatus::SUCCESS )
            return failed( __LINE__ );
          Logger::info( "Copperbell boulder strikes, servant interception, reset and Gyges kill passed" );
          continue;
        }
        if( key == "Camio" )
        {
          auto demon = pFight->getBNpc( 4265636 );
          pPlayer->setPos( demon->getPos(), false );
          demon->aggro( pPlayer );
          tick();
          defeat( 4265636 );
          tick();
          now += 24900;
          tick();
          auto raised = pFight->getBNpc( 4265636 );
          if( !raised || !raised->isAlive() || raised == demon || raised->getHp() != raised->getMaxHp() / 2 )
            return failed( __LINE__ );
          pFight->reset();
        }
        const bool titanHard = name == "theNavelHard";
        const auto finalMask = titanHard ? 0x2f : 0x27;
        if( titanHard )
        {
          auto boss = pFight->getBNpc( 4145873 );
          pPlayer->setPos( boss->getPos(), false );
          boss->aggro( pPlayer );
          const auto& rules = def.actions.at( 1801 );
          if( std::none_of( rules.begin(), rules.end(), []( const auto& rule ) {
                return rule.rotation.front() == 650 && rule.randomPlayer && !rule.targetSelf;
              } ) )
            return failed( __LINE__ );
          // Crossing all thresholds together must still show three separate rings.
          boss->setHp( boss->getMaxHp() * 55 / 100 );
          tick();
          struct Break { float radius; uint8_t before, ring; uint16_t music; };
          for( const auto step : { Break{ 23.f, 0x20, 3, 158 }, Break{ 20.f, 0x23, 4, 159 }, Break{ 16.f, 0x27, 8, 160 } } )
          {
            if( instance.getCurrentBGM() != step.music - 1 )
              return failed( __LINE__ );
            for( int i = 0; i < 30; ++i )
              tick();
            if( !boss->hasFlag( Entity::Invisible ) || pFight->getSafeRadius() != step.radius ||
                instance.getCurrentBGM() != step.music ||
                instance.getDirectorVar( 0 ) != step.before || instance.getDirectorVar( 1 ) != step.ring ||
                pFight->outsidePlatform( { 0, 0, step.radius + 1 } ) || pFight->getBNpc( 72000501 ) )
              return failed( __LINE__ );
            for( int i = 0; i < 35; ++i )
              tick();
            if( boss->hasFlag( Entity::Invisible ) || pFight->getPlatformRadius() != step.radius ||
                instance.getEntrySceneParams( true ).front() != step.music ||
                instance.getDirectorVar( 0 ) != ( step.before | step.ring ) || instance.getDirectorVar( 1 ) ||
                !pFight->outsidePlatform( { 0, 0, step.radius + 1 } ) )
              return failed( __LINE__ );
            for( int i = 0; i < 17; ++i )
              tick();
          }
          pFight->reset();
          tick();
          if( instance.getDirectorVar( 0 ) != 0x20 || instance.getDirectorVar( 1 ) || instance.getCurrentBGM() != 157 )
            return failed( __LINE__ );
        }
        if( !def.waves.empty() && def.waves.front().deadlineMs )
        {
          const auto& wave = def.waves.front();
          auto pSource = pFight->getBNpc( wave.source );
          if( name == "navel" )
            pSource->setPos( pFight->getPos() + Common::Vector3{ 8, 0, 0 } );
          pPlayer->setPos( pSource->getPos(), false );
          pSource->aggro( pPlayer );
          pSource->setHp( pSource->getMaxHp() * wave.hpMax / 100 );
          tick();
          if( key == "Titan" && name == "navel" )
          {
            // Each Weight circle needs its own invisible cast source.
            std::set< uint32_t > ids;
            for( const auto& circle : pSource->getSubActors() )
            {
              NpcSpawnPacket spawn( *pSource, *pPlayer, &circle );
              if( !circle.actorId || spawn.getSourceActor() != circle.actorId || !ids.insert( circle.actorId ).second ||
                  spawn.data().NpcId != 434 || spawn.data().ModelCharaId != 480 || !( spawn.data().Flag & 8 ) ||
                  spawn.data().PermissionInvisibility || spawn.data().ParentId )
                return failed( __LINE__ );
            }
            if( ids.size() != 2 )
              return failed( __LINE__ );
            for( const float radius : { 23.f, 20.f } )
            {
              const float launchDistance = radius == 23.f ? 8.f : 0.f;
              if( instance.getCurrentBGM() != ( radius == 23.f ? 157 : 158 ) )
                return failed( __LINE__ );
              for( int i = 0; i < 6; ++i )
                tick();
              if( !pSource->hasFlag( Entity::Invisible ) || !pSource->hasFlag( Entity::Untargetable ) ||
                  std::abs( Common::Util::distance( pSource->getPos(), pFight->getPos() ) - launchDistance ) > 0.1f )
                return failed( __LINE__ );
              tick();
              if( !pSource->hasFlag( Entity::Invisible ) || pSource->getAgentId() != -1 ||
                  Common::Util::distance( pSource->getPos(), pFight->getPos() ) > 0.1f || instance.getDirectorVar( 1 ) )
                return failed( __LINE__ );
              for( int i = 0; i < 23; ++i )
                tick();
              if( instance.getDirectorVar( 0 ) != ( radius == 23.f ? 0x20 : 0x23 ) ||
                  instance.getCurrentBGM() != ( radius == 23.f ? 158 : 160 ) ||
                  instance.getDirectorVar( 1 ) != ( radius == 23.f ? 0x03 : 0x04 ) || pFight->getSafeRadius() != radius ||
                  pFight->outsidePlatform( { 0, 0, radius + 1 } ) || !pSource->hasFlag( Entity::Untargetable ) ||
                  pFight->getBNpc( wave.layouts.front() ) )
                return failed( __LINE__ );
              for( int i = 0; i < 35; ++i )
                tick();
              if( instance.getDirectorVar( 0 ) != ( radius == 23.f ? 0x23 : 0x27 ) ||
                  instance.getDirectorVar( 1 ) || pFight->getPlatformRadius() != radius ||
                  !pFight->outsidePlatform( { 0, 0, radius + 1 } ) ||
                  pSource->hasFlag( Entity::Invisible | Entity::Untargetable ) || !pSource->hasFlag( Entity::Immobile ) )
                return failed( __LINE__ );
              for( int i = 0; i < 17; ++i )
                tick();
            }
          }
          now += wave.deadlineMs - 101;
          tick();
          if( !pFight->getBNpc( wave.layouts.front() ) )
            return failed( __LINE__ );
          tick();
          if( ( name == "navel" && ( instance.getDirectorVar( 0 ) != 0x20 || instance.getDirectorVar( 1 ) ||
                                     instance.getCurrentBGM() != 157 ) ) ||
              pFight->getBNpc( wave.layouts.front() ) || pFight->getBNpc( wave.source ) == pSource ||
              pFight->getStatus() != EncounterStatus::IDLE )
            return failed( __LINE__ );
          if( wave.exposePart )
          {
            auto replacement = pFight->getBNpc( wave.source );
            if( !replacement || NpcSpawnPacket( *replacement, *pPlayer ).data().PartsState[ 1 ] != 0 )
              return failed( __LINE__ );
          }
          pPlayer->setHp( 100 );
          pPlayer->setStatus( Common::ActorStatus::Idle );
          Logger::info( "Timed objective failure and retry passed" );
        }
        // The last Slithertwine is across the middle gate. The five nearby outlaws
        // are one storey above it, accessible only through the upper gate.
        if( contentId == 10008 && key == "GuardPost" && pFight->getBNpc( 3649667 ) )
          return failed( __LINE__ );
        if( !def.waves.empty() && !def.waves.front().source )
        {
          if( contentId == 10008 )
          {
            const auto gateName = step.at( "open" ).front().get< std::string >();
            auto gate = instance.getEObjByName( gateName );
            auto crate = pFight->getBNpc( def.participants.front().layoutId );
            const auto& guards = def.waves.front().layouts;
            if( ( key == "MiddleBarricade" && guards != std::vector< uint32_t >{ 3649667 } ) ||
                ( key == "UpperBarricade" &&
                  ( def.waves.size() != 2 || guards != std::vector< uint32_t >{ 3649668, 3649669, 3649670, 3649671, 3649672 } ||
                    def.waves[ 1 ].layouts != std::vector< uint32_t >{ 3649691, 3649692 } ) ) )
              return failed( __LINE__ );
            // Unused layout markers previously exhausted the client's event object slots.
            if( instance.getEObjByBaseId( 2000989 ) || !gate || !crate ||
                gate->getBoundInstanceId() != crate->getBoundInstanceId() ||
                !crate->hasFlag( Entity::Immobile ) || crate->hasFlag( Entity::Untargetable ) )
              return failed( __LINE__ );
            pPlayer->setPos( crate->getPos(), false );
            crate->aggro( pPlayer );
            tick();
            if( !gateMatches( gateName, true ) || gate->getState() != 13 )
              return failed( __LINE__ );
            // From the lower stairs only the barricade itself is a valid line-of-sight target.
            if( crate->getLayoutId() == 3689199 )
            {
              const Common::Vector3 stairs{ -119.243f, 1.85868f, -51.447f };
              auto nav = instance.getNaviProvider();
              if( !nav->visible( stairs, crate->getPos(), crate->getId() ) || nav->visible( stairs, crate->getPos() ) )
                return failed( __LINE__ );
            }
            crate->takeDamage( crate->getHp(), false );
            tick();
            if( crate->isAlive() || !gateMatches( gateName, false ) || gate->getState() != 8 ||
                !gate->getPermissionInvisibility() || !pFight->getBNpc( def.waves.front().layouts.front() ) )
              return failed( __LINE__ );
          }
          if( key == "Kottos" )
          {
            const auto& rules = def.actions.at( 548 );
            const auto rule989 = std::find_if( rules.begin(), rules.end(), []( const auto& rule ) {
              return !rule.rotation.empty() && rule.rotation.front() == 989;
            } );
            if( rule989 == rules.end() || rule989->rotation.size() != 1 ||
                rule989->initialDelayMs != 5000 || rule989->cooldownMs != 12000 )
              return failed( __LINE__ );
            const std::set< uint32_t > sifterLayouts{ 4087098, 4127514, 4127515, 4086956 };
            size_t initialSifters = 0, sifters = 0, flambeaux = 0;
            for( const auto& npc : def.participants )
              if( !npc.timelineOnly && sifterLayouts.count( npc.layoutId ) )
                ++initialSifters;
            for( const auto& wave : def.waves )
              for( auto layout : wave.layouts )
              {
                if( sifterLayouts.count( layout ) )
                  ++sifters;
                if( layout == 4086957 )
                  ++flambeaux;
              }
            if( initialSifters != 3 || sifters + initialSifters != 25 || flambeaux != 3 )
              return failed( __LINE__ );
            auto navi = instance.getNaviProvider();
            pPlayer->setPos( navi->findNearestPosition( 47.f, -9.4f, -92.f ), false );
            pFight->onEnterRange( pPlayer );
            pFight->getBNpc( 4087098 )->aggro( pPlayer );
            tick();
            pFight->setStatus( EncounterStatus::FAIL );
            tick();
            if( pFight->getBNpc( 2790179 ) || !pFight->getBNpc( 4087098 ) )
              return failed( __LINE__ );
            pFight->onEnterRange( pPlayer );
            pFight->getBNpc( 4087098 )->aggro( pPlayer );
            tick();
          }
          if( contentId != 10008 )
          {
            for( const auto& npc : def.participants )
              if( !npc.timelineOnly && npc.type != Common::BNpcType::Friendly )
                defeat( npc.layoutId );
            tick();
          }
        }
        auto pAlly = Entity::make_Player();
        pAlly->initInventory();
        pAlly->setLookAt( Common::CharaLook::Tribe, 1 );
        pAlly->setClassJob( Common::ClassJob::Conjurer );
        pAlly->setLevel( 34 );
        pAlly->setId( 0x10000004 );
        pAlly->setTerritoryId( instance.getGuId() );
        pAlly->setTerritoryTypeId( instance.getTerritoryTypeId() );
        pAlly->setHp( 100 );
        std::set< uint32_t > impIds;
        if( contentId == 10010 )
        {
          auto buso = pFight->getBNpc( 4102193 );
          tick();
          use( "Blueflame" );
          use( "Blueflame_2" );
          if( !buso || !buso->hasStatusEffect( 61 ) )
            return failed( __LINE__ );
          use( "Blueflame_1" );
          if( buso->hasStatusEffect( 61 ) )
            return failed( __LINE__ );
        }
        for( const auto& wave : def.waves )
        {
          if( key == "TempleGuardian" )
          {
            auto boss = pFight->getBNpc( 4002814 );
            auto stone = pFight->getBNpc( 4312326 );
            if( !stone || stone->getMaxHp() != 7061 || boss->getMaxHp() != 13089 || wave.staggerMs != 20000 ||
                !wave.regeneratePart || stone->hateListGetHighest() ||
                boss->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
              return failed( __LINE__ );
            NpcSpawnPacket spawn( *stone, *pPlayer );
            if( spawn.data().ObjType != 1 || spawn.data().ParentId != boss->getId() ||
                spawn.data().NpcId != 2042 || spawn.data().PartsState[ 1 ] != 0 ||
                spawn.data().Channeling || ( spawn.data().Flag & 8 ) ||
                boss->hasFlag( Entity::Immobile ) || boss->hasFlag( Entity::Untargetable ) )
              return failed( __LINE__ );
            pPlayer->setPos( boss->getPos(), false );
            boss->aggro( pPlayer );
            boss->setRot( boss->getRot() + 1.5f );
            boss->setPos( boss->getPos() + Common::Vector3{ 2.f, 0.f, 0.f } );
            tick();
            if( std::abs( Common::Util::distance( boss->getPos(), stone->getPos() ) - 1.f ) > 0.01f ||
                !boss->isFacingTarget( *stone, 0.99f ) || !pFight->isPriorityTarget( *stone ) )
              return failed( __LINE__ );
            stone->takeDamage( stone->getHp(), false );
            tick();
            boss->takeDamage( 1, false );
            now += wave.staggerMs - 200;
            tick();
            if( boss->getHp() + 1 != boss->getMaxHp() || !boss->hasStatusEffect( 2 ) ||
                !boss->hasFlag( Entity::AutoAttackDisabled ) || pFight->getBNpc( 4312326 ) != stone ||
                NpcSpawnPacket( *boss, *pPlayer ).data().PartsState[ 1 ] != 2 )
              return failed( __LINE__ );
            tick();
            auto restored = pFight->getBNpc( 4312326 );
            if( !restored || restored->getId() == stone->getId() || restored->getHp() != restored->getMaxHp() ||
                restored->getPartParentId() != boss->getId() || !pFight->isPriorityTarget( *restored ) ||
                boss->hasStatusEffect( 2 ) || boss->hasFlag( Entity::Immobile ) ||
                boss->getInvincibilityType() != Common::InvincibilityIgnoreDamage ||
                NpcSpawnPacket( *boss, *pPlayer ).data().PartsState[ 1 ] != 1 )
              return failed( __LINE__ );
            restored->takeDamage( restored->getHp(), false );
            tick();
            if( boss->getInvincibilityType() != Common::InvincibilityNone || !boss->hasStatusEffect( 2 ) )
              return failed( __LINE__ );
            Logger::info( "Guardian chest attachment, recovery and second Soulstone break passed" );
            continue;
          }
          if( wave.source )
          {
            auto pBoss = pFight->getBNpc( wave.source );
            pPlayer->setPos( pBoss->getPos(), false );
            if( key == "Tioman" )
              instance.pushActor( pPlayer );
            if( !pBoss->hateListHasActor( pPlayer ) )
              pBoss->aggro( pPlayer );
            if( !pBoss->hateListHasActor( pAlly ) )
            {
              pAlly->setPos( pBoss->getPos() + Common::Vector3{ 2.f, 0.f, 0.f }, false );
              pBoss->hateListAdd( pAlly, 1 );
            }
            if( name == "tamtara" && key == "Galvanth" )
            {
              pBoss->onActionHostile( pAlly, 5000 );
              pFight->onEnterRange( pPlayer );
              if( !pFight->isLocked() )
                pFight->onLockout();
            }
            if( key == "Adjudicator" && ( pBoss->getMaxHp() != 28885 || pBoss->getAutoAttackId() != 872 ) )
              return failed( __LINE__ );
            if( key == "Hellbender" )
            {
              pFight->onEnterRange( pPlayer );
              if( !pFight->isLocked() )
                pFight->onLockout();
            }
            if( contentId == 20027 )
            {
              pFight->onEnterRange( pPlayer );
              tick();
              if( pFight->getStatus() != EncounterStatus::ACTIVE )
                return failed( __LINE__ );
            }
            pBoss->setHp( pBoss->getMaxHp() * wave.hpMax / 100 );
            tick();
            if( contentId == 20027 )
            {
              now += 2900; // Allow Gungnir's three-second warning to expire.
              tick();
            }
            if( key == "Titan" && name == "navel" )
              for( int i = 0; i < 164; ++i )
                tick();
            // Each of the first three Hard waves crosses one Geocrush threshold.
            if( titanHard && wave.hpMax >= 55 )
              for( int i = 0; i < 82; ++i )
                tick();
            if( wave.captiveStatus )
            {
              auto pPrison = pFight->getBNpc( wave.layouts.front() );
              if( !pPrison || !pFight->isCaptive( *pAlly ) || pFight->isCaptive( *pPlayer ) ||
                  !pAlly->hasStatusEffect( wave.captiveStatus ) || pPlayer->hasStatusEffect( wave.captiveStatus ) ||
                  Common::Util::distance( pAlly->getPos(), pPrison->getPos() ) > 0.1f )
                return failed( __LINE__ );
            }
            for( auto layout : wave.protectors )
            {
              auto pProtector = pFight->getBNpc( layout );
              if( !pProtector || !pFight->isPriorityTarget( *pProtector ) || pFight->isPriorityTarget( *pBoss ) )
                return failed( __LINE__ );
              if( wave.exposePart && key == "Tioman" )
              {
                const auto slot = layout - 70003740;
                NpcSpawnPacket wing( *pProtector, *pPlayer );
                NpcSpawnPacket body( *pBoss, *pPlayer );
                if( slot > 1 || wing.data().LayoutId || wing.data().ObjType != 1 || wing.data().ParentId != pBoss->getId() ||
                    wing.data().PartsState[ 1 ] != slot || body.data().PartsState[ slot + 1 ] != 1 ||
                    pProtector->getModelChara() != 1178 || pProtector->getMaxHp() != 17242 ||
                    Common::Util::distance( pBoss->getPos(), pProtector->getPos() ) < 3.f )
                  return failed( __LINE__ );
              }
              else if( wave.exposePart )
              {
                NpcSpawnPacket heart( *pProtector, *pPlayer );
                NpcSpawnPacket body( *pBoss, *pPlayer );
                if( ( !titanHard && ( pBoss->getMaxHp() != 26070 || pProtector->getMaxHp() != 5332 ) ) ||
                    heart.data().ObjType != 1 || heart.data().ParentId != pBoss->getId() ||
                    heart.data().NpcId != ( titanHard ? 1508 : 1507 ) || heart.data().PartsState[ 1 ] != 0 ||
                    ( heart.data().Flag & 8 ) || body.data().ObjType != 5 || body.data().PartsState[ 1 ] != 1 )
                  return failed( __LINE__ );
                // The client follows the chest bone. Check that the combat
                // target also moves in front of Titan as he turns.
                const auto before = pProtector->getPos();
                pBoss->setRot( pBoss->getRot() + 1.5f );
                tick();
                if( Common::Util::distance( before, pProtector->getPos() ) < 1.f ||
                    std::abs( Common::Util::distance( pBoss->getPos(), pProtector->getPos() ) - 2.25f ) > 0.01f ||
                    !pBoss->isFacingTarget( *pProtector, 0.99f ) )
                  return failed( __LINE__ );
                Logger::info( "Titan heart parent, visible chest, target slot and facing passed" );
              }
              if( name == "tamtara" )
              {
                NpcSpawnPacket spawn( *pProtector, *pPlayer );
                if( !impIds.insert( pProtector->getId() ).second || !pProtector->isAlive() ||
                    spawn.data().LayoutId != ( impIds.size() == 3 ? 2029065u : 2029064u ) )
                  return failed( __LINE__ );
                if( spawn.data().MainTarget != pAlly->getId() || spawn.data().ChannelingTarget != pBoss->getId() || spawn.data().Channeling != 1 ||
                    spawn.data().ContentId != instance.getDirectorId() || spawn.data().Flag != 3 ||
                    spawn.data().ActiveType != 3 || spawn.data().HpMax != 516 || monsterBaseExp( *pProtector ) != 61 )
                  return failed( __LINE__ );
              }
            }
            if( name == "tamtara" )
              for( auto layout : wave.layouts )
              {
                auto add = pFight->getBNpc( layout );
                if( !add || ( add->getBNpcNameId() != 456 && add->getMaxHp() != 172 ) || monsterBaseExp( *add ) != 61 )
                  return failed( __LINE__ );
                if( key == "Galvanth" )
                {
                  pFight->onEnterRange( add );
                  pFight->onExitRange( add );
                  if( add->getBoundEncounterId() != pFight->getId() || add->hateListGetHighest() != pAlly ||
                      add->hateListGetValue( pAlly ) != 1 )
                    return failed( __LINE__ );
                  add->onActionHostile( pPlayer, 10 );
                  if( add->getTargetId() != pPlayer->getId() || pBoss->hateListGetHighest() != pAlly )
                    return failed( __LINE__ );
                }
              }
            if( key == "Tioman" )
            {
              now += 3200;
              tick();
              auto helper = pFight->getBNpc( 5778003 );
              if( !helper || !helper->hasFlag( Entity::Untargetable ) )
                return failed( __LINE__ );
              size_t circles = 0;
              for( const auto& slot : helper->getSubActors() )
                if( slot.pAction && slot.pAction->getId() == 3818 )
                  ++circles;
              if( circles != 4 )
                return failed( __LINE__ );
              Logger::info( "Tioman wing slots and Heavensfall helper casts passed" );
            }
            if( wave.exposePart && !wave.protectors.empty() &&
                ( !pBoss->hasFlag( Entity::Untargetable ) || !pBoss->hasFlag( Entity::Immobile ) ) )
              return failed( __LINE__ );
            if( ( !wave.protectors.empty() || !wave.device.empty() ) && pBoss->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
              return failed( __LINE__ );
          }
          bool exploded = false;
          if( key == "Kottos" && wave.layouts.front() == 2790179 )
          {
            auto boss = pFight->getBNpc( 2790179 );
            if( !boss || boss->getMaxHp() != 2214 || monsterBaseExp( *boss ) != 1429 ||
                boss->hateListGetHighest() != pPlayer )
              return failed( __LINE__ );
            pPlayer->addInRangeActor( boss );
            pPlayer->setPos( boss->getPos() + Common::Vector3{ 2.f, 0.f, 0.f }, false );
            boss->setHp( boss->getMaxHp() * 70 / 100 );
            for( int i = 0; i < 80 && !boss->getCurrentAction(); ++i )
              tick();
            auto cast = boss->getCurrentAction();
            if( !cast || cast->getId() != 694 || cast->getCastTime() != 2500 )
              return failed( __LINE__ );
            cast->execute();
            boss->setCurrentAction( nullptr );
            resolveActionResults( 694 );
            if( !boss->hasStatusEffect( 63 ) )
              return failed( __LINE__ );
            pPlayer->removeInRangeActor( *boss );
            tick();
          }
          if( key == "Kottos" && wave.layouts.front() == 4086957 )
          {
            auto bomb = pFight->getBNpc( 4086957 );
            if( !bomb || bomb->getMaxHp() != 276 )
              return failed( __LINE__ );
            // Exercise the combat controller before damaging the add. A disconnected
            // spawn used to put it in invulnerable retreat before the first hit.
            const auto start = bomb->getPos();
            if( !instance.getNaviProvider()->isPointReachable( start, pPlayer->getPos() ) )
              return failed( __LINE__ );
            for( int i = 0; i < 12; ++i )
            {
              bomb->update( now += 100 );
              tick();
            }
            const auto hp = bomb->getHp();
            bomb->takeDamage( 50, false );
            if( bomb->hateListGetHighest() != pPlayer || bomb->getHp() != hp - 50 ||
                Common::Util::distance( bomb->getPos(), pPlayer->getPos() ) >= Common::Util::distance( start, pPlayer->getPos() ) )
              return failed( __LINE__ );
            if( !pFight->isPriorityTarget( *bomb ) )
              return failed( __LINE__ );
            if( &wave == &def.waves[ 3 ] ) // First Flambeau after the sifter packs.
            {
              instance.pushActor( pPlayer );
              pPlayer->addInRangeActor( bomb );
              now += 500;
              tick();
              now += 14100;
              tick();
              auto cast = bomb->getCurrentAction();
              if( !cast || cast->getId() != 337 || cast->getCastTime() != 3000 )
                return failed( __LINE__ );
              pPlayer->setPos( start + Common::Vector3{ 15.f, 0.f, 0.f }, false );
              // Leave the bomb as the last member of the pack.
              for( auto layout : wave.layouts )
                if( layout != 4086957 )
                  defeat( layout );
              cast->execute();
              bomb->setCurrentAction( nullptr );
              now += 3000;
              tick();
              if( bomb->isAlive() )
                return failed( __LINE__ );
              pPlayer->setPos( instance.getNaviProvider()->findNearestPosition( 47.f, -9.4f, -92.f ), false );
              pFight->onEnterRange( pPlayer );
              exploded = true;
            }
          }
          if( contentId == 10009 && wave.layouts.front() == 4098752 )
          {
            tick();
            now += 12100;
            tick();
            if( pFight->getBNpc( 4098752 ) || pFight->getBNpc( 4098758 ) || !pFight->getBNpc( 4098739 ) )
              return failed( __LINE__ );
            defeat( 4098739 );
            continue;
          }
          if( key == "Hellbender" && wave.source == 3997806 )
          {
            auto dragon = pFight->getBNpc( 3977798 );
            if( !dragon || pFight->getBNpc( wave.source )->isAlive() || !pFight->isLocked() )
              return failed( __LINE__ );
            const auto retreatBoundary = ( dragon->getMaxHp() * 71 + 99 ) / 100;
            dragon->setHp( retreatBoundary );
            tick();
            if( pFight->getStatus() != EncounterStatus::ACTIVE )
              return failed( __LINE__ );
            dragon->setHp( retreatBoundary - 1 );
            tick();
            if( pFight->getStatus() != EncounterStatus::SUCCESS || pFight->getBNpc( 3977798 ) )
              return failed( __LINE__ );
            continue;
          }
          if( !exploded )
            for( auto layout : wave.layouts )
            {
              if( contentId == 14 && key == "DemonWall" )
              {
                auto lane = pFight->getBNpc( layout );
                if( !lane || lane->getHp() != 2778 || !lane->hasFlag( Entity::Untargetable ) ||
                    lane->getInvincibilityType() != Common::InvincibilityIgnoreDamage || pFight->isPriorityTarget( *lane ) )
                  return failed( __LINE__ );
                continue;
              }
              if( contentId == 16 && ( layout == 4323731 || layout == 4311177 || layout == 4334406 ||
                                        layout == 4311512 || layout == 4331588 || layout == 4335326 ) )
              {
                auto helper = pFight->getBNpc( layout );
                if( !helper || !helper->isAlive() || !helper->hasFlag( Entity::Untargetable ) ||
                    !helper->hateListGetHighest() || helper->getInvincibilityType() != Common::InvincibilityIgnoreDamage || pFight->isPriorityTarget( *helper ) )
                  return failed( __LINE__ );
                continue;
              }
              if( contentId == 13 && layout >= 70001304 && layout <= 70001308 )
              {
                // Both the ledge attackers and Void Pitch leave with their boss.
                auto helper = pFight->getBNpc( layout );
                if( !helper || !helper->isAlive() || !helper->hasFlag( Entity::Untargetable ) ||
                    helper->getMaxHp() != ( layout == 70001308 ? 2150u : 645000u ) ||
                    helper->getInvincibilityType() != Common::InvincibilityIgnoreDamage || pFight->isPriorityTarget( *helper ) )
                  return failed( __LINE__ );
                continue;
              }
              if( contentId == 20027 )
              {
                auto spear = pFight->getBNpc( layout );
                if( !spear || !spear->isAlive() )
                  return failed( __LINE__ );
                continue;
              }
              defeat( layout );
              if( key == "Tioman" && layout == 70003740 )
              {
                tick();
                auto body = pFight->getBNpc( wave.source );
                NpcSpawnPacket spawn( *body, *pPlayer );
                if( spawn.data().PartsState[ 1 ] != 2 || spawn.data().PartsState[ 2 ] != 1 ||
                    !body->hasFlag( Entity::Untargetable ) )
                  return failed( __LINE__ );
              }
            }
          if( contentId == 10010 )
          {
            tick();
            auto buso = pFight->getBNpc( 4102193 );
            if( !buso->hasStatusEffect( 61 ) )
              return failed( __LINE__ );
            use( "HoundFire" + std::to_string( &wave - def.waves.data() ) );
            if( buso->hasStatusEffect( 61 ) )
              return failed( __LINE__ );
          }
          if( wave.holdSource )
          {
            auto source = pFight->getBNpc( wave.source );
            const auto hp = source->getHp();
            source->takeDamage( hp + 1, false );
            if( !hp || source->getHp() != hp )
              return failed( __LINE__ );
          }
          for( const auto& device : wave.switches )
          {
            if( !pFight->getAvailableDevice() || pFight->getAvailableDevice()->getName() != device )
              return failed( __LINE__ );
            use( device );
          }
          tick();
          if( wave.source == 70002926 && !wave.protectors.empty() )
          {
            if( !dungeon.wildCardRadius() )
              return failed( __LINE__ );
            now += 24000;
            tick();
            tick();
            if( dungeon.wildCardRadius() )
              return failed( __LINE__ );
          }
          if( wave.staggerMs )
          {
            auto boss = pFight->getBNpc( wave.source );
            // The guardian is vulnerable while staggered. Titan leaves the platform instead.
            const bool airborne = wave.takeoffAction != 0;
            if( wave.exposePart && NpcSpawnPacket( *boss, *pPlayer ).data().PartsState[ 1 ] != 2 )
              return failed( __LINE__ );
            if( !boss->hasFlag( Entity::AutoAttackDisabled ) ||
                ( airborne ? !boss->hasFlag( Entity::Untargetable ) : !boss->hasStatusEffect( 2 ) ) )
              return failed( __LINE__ );
            const auto hp = boss->getHp();
            boss->takeDamage( 1, false );
            if( boss->getHp() != ( airborne ? hp : hp - 1 ) )
              return failed( __LINE__ );
            if( airborne && key == "Titan" )
            {
              if( instance.getCurrentBGM() != 160 )
                return failed( __LINE__ );
              for( int i = 0; i < 25; ++i )
                tick();
              if( !boss->hasFlag( Entity::Invisible ) || instance.getDirectorVar( 1 ) || instance.getCurrentBGM() != 160 )
                return failed( __LINE__ );
              for( int i = 0; i < 24; ++i )
                tick();
              if( !boss->hasFlag( Entity::Invisible ) || instance.getDirectorVar( 1 ) )
                return failed( __LINE__ );
              for( int i = 0; i < 2; ++i )
                tick();
              if( boss->hasFlag( Entity::Invisible ) || !boss->hasFlag( Entity::Immobile ) ||
                  instance.getDirectorVar( 0 ) != finalMask || instance.getCurrentBGM() != 160 )
                return failed( __LINE__ );
              now += wave.staggerMs - 5100;
            }
            else
              now += wave.staggerMs;
            tick();
            if( airborne && key == "Titan" && instance.getEntrySceneParams( true ).front() != 156 )
              return failed( __LINE__ );
            if( boss->hasFlag( Entity::AutoAttackDisabled ) || boss->hasStatusEffect( 2 ) ||
                ( airborne && ( boss->hasFlag( Entity::Untargetable ) || pFight->getSafeRadius() != ( titanHard ? 16.f : 20.f ) ||
                                instance.getDirectorVar( 0 ) != finalMask || instance.getDirectorVar( 1 ) ||
                                boss->getInvincibilityType() != ( titanHard ? Common::InvincibilityStayAlive :
                                                                             Common::InvincibilityNone ) ) ) )
              return failed( __LINE__ );
          }
          if( wave.captiveStatus && ( pFight->isCaptive( *pAlly ) || pAlly->hasStatusEffect( wave.captiveStatus ) ) )
            return failed( __LINE__ );
        }
        if( key == "GilTurtle" )
        {
          for( uint32_t layout = 3538837; layout <= 3538842; ++layout )
            defeat( layout );
          use( "Herbpatch" );
          if( pFight->getStatus() == EncounterStatus::SUCCESS || !dungeon.partyDestination() )
            return failed( __LINE__ );
          pFight->getBNpc( 3538835 )->setPos( *dungeon.partyDestination(), false );
          use( "Herbpatch" );
          tick();
          if( pFight->getStatus() != EncounterStatus::SUCCESS )
            return failed( __LINE__ );
        }
        if( contentId == 23 && key == "KrakenSArm" )
        {
          pPlayer->setPos( { -326.f, 2.f, 38.f }, false );
          if( !instance.getPlayers().count( pPlayer->getId() ) )
            instance.pushActor( pPlayer );
          pFight->onEnterRange( pPlayer );
          auto arm = pFight->getBNpc( 4724958 );
          Action::Action clearout( arm, 2210, 0 );
          clearout.setTargetId( arm->getId() );
          clearout.setPos( arm->getPos() );
          const auto offset = Common::Vector3{ arm->getRadius() + 1.f, 0.f, 0.f };
          if( !clearout.init( 165 ) || clearout.getCastTime() != 4000 || clearout.coversPosition( arm->getPos() ) ||
              !clearout.coversPosition( arm->getPos() + offset ) || !clearout.coversPosition( arm->getPos() - offset ) ||
              clearout.coversPosition( arm->getPos() + Common::Vector3{ 15.f, 0.f, 0.f } ) )
            return failed( __LINE__ );
          arm->aggro( pPlayer );
          tick();
          if( pFight->getStatus() != EncounterStatus::ACTIVE )
            return failed( __LINE__ );
          for( const auto [ first, second ] : { std::pair{ 4724958u, 4738419u }, { 4738425u, 4738420u },
                                                { 4738421u, 4738423u }, { 4738424u, 4738422u } } )
          {
            if( !pFight->getBNpc( first ) || pFight->getBNpc( first )->getMaxHp() != 6889 ||
                !pFight->getBNpc( second ) || !pFight->getBNpc( second )->hasFlag( Entity::Untargetable ) )
              return failed( __LINE__ );
            defeat( first );
            tick();
            if( !pFight->getBNpc( second ) || pFight->getBNpc( second )->getMaxHp() != 6889 ||
                pFight->getBNpc( second )->hasFlag( Entity::Untargetable ) )
              return failed( __LINE__ );
            defeat( second );
            tick();
          }
          for( auto layout : { 4738426u, 4738427u } )
          {
            if( pFight->getStatus() != EncounterStatus::ACTIVE || !pFight->getBNpc( layout ) ||
                pFight->getBNpc( layout )->getMaxHp() != 18307 )
              return failed( __LINE__ );
            defeat( layout );
            tick();
          }
          if( pFight->getStatus() != EncounterStatus::SUCCESS )
            return failed( __LINE__ );
        }
        if( contentId == 20027 )
        {
          const auto spearLayout = def.waves.front().layouts.front();
          auto spear = pFight->getBNpc( spearLayout );
          auto boss = pFight->getBNpc( def.waves.front().source );
          if( !spear || !spear->isAlive() || !boss )
            return failed( __LINE__ );
          now += 46000;
          tick();
          if( pFight->getBNpc( spearLayout ) != spear )
            return failed( __LINE__ );
          boss->setHp( boss->getMaxHp() * 15 / 100 );
          tick();
          defeat( boss->getLayoutId() );
          tick();
          if( pFight->getStatus() != EncounterStatus::SUCCESS || instance.getActiveBNpcByLayoutId( spearLayout ) )
            return failed( __LINE__ );
          Logger::info( "Odin cleared with live Gungnirs and removed the remaining spears" );
        }
        if( !def.waves.empty() && def.waves.back().source && key != "GilTurtle" &&
            pFight->getStatus() != EncounterStatus::SUCCESS &&
            pFight->getBNpc( def.waves.back().source )->getInvincibilityType() != Common::InvincibilityNone )
          return failed( __LINE__ );
        // A kited Vanguard died thirteen yalms from the client layout in a live run.
        const Common::Vector3 westDeath{ -27.7134f, 74.3069f, 114.928f };
        if( contentId == 15 && key == "WestSupply" )
        {
          auto carrier = pFight->getBNpc( 4324134 );
          if( !carrier || instance.getEObjByName( "Incendiary#37" ) )
            return failed( __LINE__ );
          carrier->setPos( westDeath, false );
        }
        if( pFight->getStatus() != EncounterStatus::SUCCESS )
        {
          for( const auto& npc : def.participants )
            if( auto pNpc = pFight->getBNpc( npc.layoutId ); pNpc && pNpc->isAlive() && npc.type != Common::BNpcType::Friendly &&
                !( npc.completionRole != EncounterBNpcCompletionRole::Required && pNpc->hasFlag( Entity::Untargetable ) ) &&
                !( contentId == 10008 && pNpc->getBNpcNameId() == 1385 ) )
              defeat( npc.layoutId );
          tick();
        }
        if( contentId == 15 && key == "WestSupply" )
        {
          auto pickup = instance.getEObjByName( "Incendiary#37" );
          if( !pickup || pickup->getPermissionInvisibility() || Common::Util::distance( pickup->getPos(), westDeath ) > 0.1f )
            return failed( __LINE__ );
        }
        if( pFight->getStatus() != EncounterStatus::SUCCESS )
          return failed( __LINE__ );
        if( contentId == 20013 )
        {
          // The lethal tick can start the orb phase without a party; clear it.
          if( dungeon.ultimaMoveAt() || dungeon.ultimaDone() ||
              dungeon.ultimaOrbs()[ 0 ] || dungeon.ultimaOrbs()[ 1 ] ||
              dungeon.ultimaOrbs()[ 2 ] || dungeon.ultimaOrbs()[ 3 ] )
            tick();
          if( dungeon.ultimaMoveAt() || dungeon.ultimaDone() ||
              dungeon.ultimaOrbs()[ 0 ] || dungeon.ultimaOrbs()[ 1 ] ||
              dungeon.ultimaOrbs()[ 2 ] || dungeon.ultimaOrbs()[ 3 ] )
            return failed( __LINE__ );
        }
        if( name == "stoneVigil" )
        {
          const auto gate = key == "ChudoYudo" ? "sgbg_r1d1_t1_fwal1" : "sgbg_r1d1_t1_fwal1_1";
          const auto z = key == "ChudoYudo" ? 91.f : -94.f;
          if( !gateMatches( gate, false ) || !dungeon.getCheckpoint() || dungeon.getCheckpoint()->z != z ||
              instance.getEObjByName( gate )->getState() != 5 )
            return failed( __LINE__ );
        }
        if( name == "sohmAl" && ( key == "Myath" || key == "Raskovnik" ) && instance.getCurrentBGM() != 301 )
          return failed( __LINE__ );
        if( key == "Titan" && instance.getCurrentBGM() != 156 )
          return failed( __LINE__ );
      }
    }
    tick();
    if( contentId == 15 )
    {
      const auto open = [&]( const char* key, uint8_t state, uint32_t mask ) {
        auto gate = instance.getEObjByName( key );
        return gate && gate->getState() == state && gate->getAnimation() == mask &&
               !gate->isCollisionEnabled() && gate->getPermissionInvisibility() == 7;
      };
      auto rubble = instance.getEObjByName( "unknown_17" );
      if( !rubble || rubble->getState() != 10 || rubble->isCollisionEnabled() || rubble->getPermissionInvisibility() ||
          !open( "unknown_13", 17, 128 ) ||
          !open( "unknown_21", 7, 4 ) || !open( "unknown_19", 7, 4 ) )
        return failed( __LINE__ );
    }
    if( !checkObjectives( expectedMask ) ||
        ( contentId == 11 && expectedMask != 7 ) || ( contentId == 13 && expectedMask != 15 ) ||
        ( contentId == 15 && ( instance.getDirectorVar( 1 ) != 255 || instance.getDirectorVar( 2 ) != 3 ||
                               instance.getDirectorVar( 4 ) != 2 || instance.getDirectorVar( 5 ) != 2 ||
                               instance.getDirectorVar( 6 ) != 2 || instance.getDirectorVar( 7 ) != 3 ||
                               instance.getDirectorVar( 8 ) != 2 || instance.getDirectorVar( 9 ) != 2 ) ) ||
        ( contentId == 29 && expectedMask != 7 ) || ( contentId == 30 && expectedMask != 127 ) )
      return failed( __LINE__ );
    if( name == "brayflox" && instance.getDirectorVar( 0 ) != 31 )
      return failed( __LINE__ );
    const auto firstOpened = now + 60000;
    if( name == "tamtara" || name == "copperbell" )
    {
      auto coffers = dungeon.getCoffers( *pPlayer );
      const bool copper = name == "copperbell";
      if( coffers.size() != ( copper ? 5 : 9 ) || coffers.back().LayoutId != ( copper ? 4056806 : 2350008 ) ||
          coffers.back().BaseId != ( copper ? 56 : 14 ) )
        return failed( __LINE__ );
      auto& coffer = coffers.back();
      auto decode = []( uint16_t value ) { return value * ( 2000.f / 65535.f ) - 1000.f; };
      pPlayer->setPos( { decode( coffer.Pos[ 0 ] ), decode( coffer.Pos[ 1 ] ), decode( coffer.Pos[ 2 ] ) }, false );
      if( !dungeon.openTreasure( *pPlayer, coffer.TreasureId ) || dungeon.openTreasure( *pPlayer, coffer.TreasureId ) ||
          !dungeon.getLootRights( *pPlayer ).empty() || dungeon.getCoffers( *pPlayer ).size() != coffers.size() - 1 )
        return failed( __LINE__ );
      auto item = pPlayer->getItemAt( Common::Bag0, 0 );
      if( !item || item->getId() != 4551 || item->getStackSize() != 1 || !pPlayer->removeItem( 4551 ) )
        return failed( __LINE__ );
      auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
      db.execute( "DELETE FROM charaglobalitem WHERE CharacterId = 0 AND deleted = 1 AND ItemId = " +
                  std::to_string( item->getUId() ) );
      route.at( "treasure" ).erase( coffers.size() - 1 );
    }
    if( !openRouteTreasure( dungeon, *pPlayer, route, firstOpened ) )
      return failed( __LINE__ );
    const auto rights = dungeon.getLootRights( *pPlayer );
    if( rights.size() != route.at( "treasure" ).size() + ( name == "sohmAl" ? 3 : 0 ) )
      return failed( __LINE__ );
    if( !rights.empty() )
    {
      const auto& last = rights.back();
      if( !last.Valid || !last.ItemId || !last.TreasureId || last.Quantity != 1 || last.Choice ||
          last.TimeLeft <= 0 || last.TimeLeft > last.TimeLimit || last.TimeLimit != 300 ||
          dungeon.vote( *pPlayer, "list" ).find( "Treasure (" ) != 0 )
        return failed( __LINE__ );

      // UI requests contain a 32-bit slot. Never truncate it to the result packet's byte.
      auto select = [ & ]( uint32_t slot, uint8_t action ) {
        return dungeon.selectLoot( *pPlayer, last.TreasureId, slot, action );
      };
      pPlayer->setTerritoryId( 0 );
      if( !select( last.Slot, 5 ).empty() || !dungeon.getLootRights( *pPlayer ).empty() )
        return failed( __LINE__ );
      pPlayer->setTerritoryId( instance.getGuId() );
      if( !select( last.Slot + 256, 5 ).empty() || !select( last.Slot, 0 ).empty() ||
          !dungeon.selectLoot( *pPlayer, 0, last.Slot, 5 ).empty() ||
          dungeon.getLootRights( *pPlayer ).size() != rights.size() )
        return failed( __LINE__ );

      if( last.Right == 1 && select( last.Slot, 1 ).find( "Your current job" ) != 0 )
        return failed( __LINE__ );
      // Feed the 3.3 wire layout to the actual handler, including a truncated selection.
      using namespace Network::Packets;
      auto pRight = makeZonePacket< FFXIVIpcLootRight >( pPlayer->getId() );
      pRight->data() = last;
      const auto bytes = pRight->getContent();
      const auto header = sizeof( FFXIVARR_IPC_HEADER );
      if( bytes.size() != header + 56 || bytes[ 2 ] != 0xB9 || bytes[ 3 ] != 1 ||
          bytes[ header + 26 ] != last.Slot || bytes[ header + 27 ] != last.Right || bytes[ header + 29 ] != 1 )
        return failed( __LINE__ );

      using WorldPackets::Client::LootAction;
      auto checkRoll = [ & ]( LootAction action, uint8_t result, uint8_t roll ) {
        auto packet = makeLootActionResult( pPlayer->getId(), last.TreasureId, 3, action, 72 )->getContent();
        return packet.size() == header + 16 && packet[ 2 ] == 0xBA && packet[ 3 ] == 1 &&
               packet[ header + 4 ] == 3 && packet[ header + 8 ] == result && packet[ header + 9 ] == roll;
      };
      if( !checkRoll( LootAction::Need, 0, 72 ) || !checkRoll( LootAction::Greed, 1, 72 ) ||
          !checkRoll( LootAction::Pass, 4, 0 ) )
        return failed( __LINE__ );
      const auto resolved = makeLootResult( pPlayer->getId(), last.TreasureId, 3, 0x10000009, 97 )->getContent();
      if( resolved.size() != header + 16 || resolved[ 2 ] != 0xD3 || resolved[ 3 ] != 2 ||
          resolved[ header + 4 ] != 3 || resolved[ header + 8 ] != 9 || resolved[ header + 11 ] != 0x10 ||
          resolved[ header + 12 ] != 97 ||
          makeLootResult( pPlayer->getId(), last.TreasureId, 3, 0, 0 )->data().WinnerId != Common::INVALID_GAME_OBJECT_ID )
        return failed( __LINE__ );

      Network::GameConnection connection( std::make_shared< Network::Hive >(), nullptr );
      FFXIVARR_PACKET_RAW request{};
      request.data.resize( header + 8 );
      request.data[ 2 ] = 0xB5;
      request.data[ 3 ] = 1;
      std::memcpy( request.data.data() + header, &last.TreasureId, sizeof( last.TreasureId ) );
      request.data[ header + 4 ] = last.Slot;
      connection.selectLootAction( request, *pPlayer );
      if( dungeon.getLootRights( *pPlayer ).size() != rights.size() )
        return failed( __LINE__ );

      request.data.resize( header + 16 );
      request.data[ header + 8 ] = 5;
      connection.selectLootAction( request, *pPlayer );
      connection.selectLootAction( request, *pPlayer );
      if( !select( last.Slot, 5 ).empty() )
        return failed( __LINE__ );
      const auto remaining = dungeon.getLootRights( *pPlayer );
      if( remaining.size() + 1 != rights.size() )
        return failed( __LINE__ );
      for( size_t i = 0; i < remaining.size(); ++i )
        if( remaining[ i ].TreasureId != rights[ i ].TreasureId || remaining[ i ].Slot != rights[ i ].Slot ||
            remaining[ i ].ItemId != rights[ i ].ItemId || remaining[ i ].Order != rights[ i ].Order )
          return failed( __LINE__ );
    }
    if( rights.size() >= 2 )
    {
      // Resolve the second slot first. The first must keep its original deadline.
      const bool pair = rights.front().TreasureId == rights[ 1 ].TreasureId;
      if( pair && ( dungeon.selectLoot( *pPlayer, rights[ 1 ].TreasureId, 1, 5 ).find( "Passed on " ) != 0 ||
                    !dungeon.selectLoot( *pPlayer, rights[ 1 ].TreasureId, 1, 5 ).empty() ) )
        return failed( __LINE__ );
      pPlayer->setConfigFlags( Common::HideHead );
      dungeon.updateLoot( firstOpened + 299999 );
      if( dungeon.getLootRights( *pPlayer ).size() + 1 + pair != rights.size() || pPlayer->getFreeSlotsInBags() != 100 )
        return failed( __LINE__ );
      dungeon.updateLoot( firstOpened + 300000 );
      dungeon.updateLoot( firstOpened + 300001 );
      auto pAward = pPlayer->getItemAt( Common::Bag0, 0 );
      if( !pAward || pAward->getId() != rights.front().ItemId || pPlayer->getFreeSlotsInBags() != 99 ||
          dungeon.getLootRights( *pPlayer ).size() + 2 + pair != rights.size() ||
          !dungeon.selectLoot( *pPlayer, rights.front().TreasureId, rights.front().Slot, 5 ).empty() ||
          !pPlayer->removeItem( rights.front().ItemId ) )
        return failed( __LINE__ );

      // Normal discard keeps a tombstone. Release just this fixture's row before the inventory suite.
      auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
      db.execute( "DELETE FROM charaglobalitem WHERE CharacterId = 0 AND deleted = 1 AND ItemId = " +
                  std::to_string( pAward->getUId() ) );
    }
    for( size_t i = name == "sohmAl" ? 3 : 2; i < rights.size(); ++i )
      if( dungeon.vote( *pPlayer, "pass" ).find( "Passed on " ) != 0 )
        return failed( __LINE__ );
    dungeon.updateLoot( firstOpened + 400000 );
    if( !dungeon.getCoffers( *pPlayer ).empty() || pPlayer->getFreeSlotsInBags() != 100 )
      return failed( __LINE__ );
    if( dungeon.vote( *pPlayer, "list" ) != "No treasure awaiting a roll." ||
        instance.getState() != InstanceContentState::DutyFinished ||
        ( !guildhest && ( ( contentId < 10000 && !dungeon.getCheckpoint() ) || instance.getEObjByName( "Exit" )->getPermissionInvisibility() ) ) )
      return failed( __LINE__ );
    if( contentId == 10005 || contentId == 10007 || contentId == 10008 )
    {
      auto& exd = Common::Service< Data::ExdData >::ref();
      const auto sheet = exd.getRow< Excel::GuildOrder >( contentId - 10000 );
      auto& progress = pPlayer->getDutyProgress();
      if( !sheet || !progress.unlock( *pPlayer, contentId ) )
        return failed( __LINE__ );
      pPlayer->setClassJob( Common::ClassJob::Lancer );
      pPlayer->setLevel( 25 );
      auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
      const auto index = exd.getRow< Excel::ClassJob >( static_cast< uint8_t >( pPlayer->getClass() ) )->data().WorkIndex;
      const auto where = " WHERE CharacterId = 0 AND ClassIdx = " + std::to_string( index );
      auto row = db.queryOne( "SELECT COUNT(*) FROM characlass" + where );
      if( pPlayer->getCharacterId() || !row || row->get< uint32_t >( 1 ) )
        return failed( __LINE__ );
      pPlayer->insertDbClass( index, 25 );
      // Avoid creating a persistent gil item in the shared character-zero fixture.
      auto wallet = make_Item( 1, 1 );
      wallet->setStackSize( 100 );
      pPlayer->updateContainer( Common::Currency, 0, wallet );
      // The poison pool check already placed the player in this instance.
      if( contentId != 10005 )
        instance.pushActor( pPlayer );
      const auto& reward = sheet->data().Reward;
      const auto xp = pPlayer->getCurrentExp();
      const auto gil = pPlayer->getCurrency( Common::CurrencyType::Gil );
      instance.sendDutyComplete();
      instance.onEventHandlerOrder( *pPlayer, instance.getDirectorId(), 0, 0, 0, 0 );
      instance.sendDutyComplete();
      Logger::info( "Guildhest {} first clear awarded {} EXP and {} gil", contentId,
                    pPlayer->getCurrentExp() - xp, pPlayer->getCurrency( Common::CurrencyType::Gil ) - gil );
      auto relog = Entity::make_Player();
      relog->setClassJob( Common::ClassJob::Dragoon );
      const bool duplicate = claimGuildhestBonus( *relog, contentId );
      db.execute( "DELETE FROM characlass" + where );
      if( !instance.isPlayerBound( pPlayer->getId() ) || instance.getState() != InstanceContentState::DutyFinished ||
          duplicate || !progress.isCleared( contentId ) || !progress.isUnlocked( contentId + 1 ) ||
          !reward.Exp[ 0 ] || !reward.Gil[ 0 ] || !reward.Exp[ 1 ] || !reward.Gil[ 1 ] ||
          pPlayer->getCurrentExp() != xp + reward.Exp[ 0 ] ||
          pPlayer->getCurrency( Common::CurrencyType::Gil ) != gil + reward.Gil[ 0 ] )
        return failed( __LINE__ );
      instance.removeActor( pPlayer );
    }
    if( name == "totorak" && !counterAndFlags( 0, 15 ) )
      return failed( __LINE__ );
    if( name == "haukke" && !counterAndFlags( 1, 15 ) )
      return failed( __LINE__ );
    if( name == "copperbell" || name == "totorak" || name == "brayflox" || name == "sohmAl" || contentId == 11 || contentId == 13 ||
        contentId == 20007 || ( contentId == 9 && !solveScales ) )
      instance.removeActor( pPlayer );
    else
      instance.unbindPlayer( pPlayer->getId() );
    Logger::info( "{} objectives, waves, resets, treasure and exit passed", name );
    return true;
  }

  static bool testCopperbellBossStarts( uint32_t condition )
  {
    using namespace Sapphire::World::Encounter;
    struct Case
    {
      const char* command;
      const char* key;
      const char* wall;
      uint32_t layout;
      uint8_t sequence;
      uint8_t firesand;
    };
    const Case cases[] = {
      { "!boss 1", "Kottos", "sgvf_w_lvd_b0118", 4087098, 1, 0 },
      { "!boss ire", "Ire", "sgvf_w_lvd_b0118_1", 2790250, 3, 1 },
      { "!boss", "Gyges", "sgvf_w_lvd_b0118_2", 2790304, 7, 0 }
    };
    for( const auto& test : cases )
    {
      auto zone = Common::Service< Manager::TerritoryMgr >::ref().createInstanceContent( condition );
      if( !zone )
        return false;
      auto& instance = *zone->getAsInstanceContent();
      auto& dungeon = instance.getDungeon();
      auto player = Entity::make_Player();
      player->initInventory();
      player->setId( 0x10000009 );
      player->setClassJob( Common::ClassJob::Lancer );
      player->setLevel( 20 );
      player->setHp( 345 );
      player->setTerritoryId( instance.getGuId() );
      player->setTerritoryTypeId( instance.getTerritoryTypeId() );
      player->setPos( instance.getEntrancePosition().first, false );
      player->setIsLogin( false );
      if( !instance.bindPlayer( player->getId(), 4 ) )
        return false;
      instance.pushActor( player );
      instance.setState( InstanceContentState::DutyInProgress );
      player->setLoadingComplete( true );
      if( !OfflineParty::handleCommand( *player, "!boss list" ) ||
          !OfflineParty::handleCommand( *player, "!boss 3 extra" ) || dungeon.getCheckpoint() ||
          !dungeon.isCurrentObjective( "Tinykey" ) || !OfflineParty::handleCommand( *player, test.command ) )
        return false;
      auto now = Common::Util::getTimeMs();
      dungeon.update( now );
      auto fight = instance.getEncounter( test.key );
      auto wall = instance.getEObjByName( test.wall );
      auto boss = fight->getBNpc( test.layout );
      if( !boss || !boss->isAlive() || fight->getStatus() != EncounterStatus::IDLE ||
          !dungeon.getCheckpoint() || Common::Util::distance( player->getPos(), *dungeon.getCheckpoint() ) > 0.1f ||
          Common::Util::distance( player->getPos(), wall->getPos() ) > 6.f || wall->isCollisionEnabled() ||
          instance.getDirectorVar( 0 ) != test.sequence || instance.getDirectorVar( 2 ) != test.firesand ||
          instance.getEncounter( "Gatekeepers" )->getBNpc( 4021731 ) )
        return false;
      OfflineParty::handleCommand( *player, "!boss 2" );
      player->setPos( boss->getPos(), false );
      instance.movePlayerToEntrance( *player );
      if( Common::Util::distance( player->getPos(), wall->getPos() ) > 6.f || fight->getBNpc( test.layout ) != boss )
        return false;
      if( test.layout == 2790304 )
      {
        player->setPos( boss->getPos(), false );
        boss->aggro( player );
        dungeon.update( now += 100 );
        boss->takeDamage( boss->getHp(), false );
        dungeon.update( now += 100 );
        if( instance.getState() != InstanceContentState::DutyFinished || instance.getEObjByName( "Exit" )->getPermissionInvisibility() )
          return false;
        bool reward = false;
        for( const auto& coffer : dungeon.getCoffers( *player ) )
        {
          if( coffer.LayoutId == 2790310 )
            reward = true;
          else if( coffer.LayoutId != 4056806 ) // available on entry
            return false;
        }
        if( !reward )
          return false;
      }
      instance.removeActor( player );
      Logger::info( "Copperbell {} boss test start and checkpoint passed", test.key );
    }
    return true;
  }

  static bool testDungeonEnemies( InstanceContent& instance, uint32_t contentId )
  {
    auto fail = [&]( int line ) {
      Logger::error( "Dungeon enemy test failed for {} at line {}", contentId, line );
      return false;
    };
    instance.setState( InstanceContentState::DutyInProgress );
    instance.updateSpawnPoints();
    const auto now = Common::Util::getTimeMs();
    if( contentId == 25 )
    {
      auto biast = instance.getActiveBNpcByLayoutId( 9250100 );
      auto hunter = instance.getActiveBNpcByLayoutId( 9250101 );
      if( !biast || !hunter || biast->getMaxHp() != 11625 || biast->getAutoAttackId() != 870 ||
          hunter->getMaxHp() != 1977 || hunter->getAutoAttackId() != 870 )
        return fail( __LINE__ );
      for( const auto& [ id, mob ] : instance.getBNpcs() )
      {
        const auto pos = mob->getPos();
        auto floor = instance.getNaviProvider()->findNearestPosition( pos.x, pos.y, pos.z );
        if( Common::Util::distance( pos, floor ) > 0.6f )
          return fail( __LINE__ );
      }
      Logger::info( "Stone Vigil Hard corridor profiles passed" );
    }
    else if( contentId == 24 )
    {
      auto diremite = instance.getActiveBNpcByLayoutId( 4694988 );
      auto caster = instance.getActiveBNpcByLayoutId( 4695028 );
      if( !diremite || !caster || diremite->getMaxHp() != 11625 || diremite->getAutoAttackId() != 870 ||
          caster->getMaxHp() != 11625 || caster->getAutoAttackId() != 0 )
        return fail( __LINE__ );
      Logger::info( "Deepcroft Hard corridor profiles passed" );
    }
    else if( contentId == 23 )
    {
      auto parent = instance.getActiveBNpcByLayoutId( 4691782 );
      auto hornet = instance.getActiveBNpcByLayoutId( 4691514 );
      auto sprite = instance.getActiveBNpcByLayoutId( 4719784 );
      if( !parent || parent->getMaxHp() != 11625 || !hornet || hornet->getMaxHp() != 11625 ||
          !sprite || sprite->getMaxHp() != 9470 || instance.getActiveBNpcByLayoutId( 4725438 ) )
        return fail( __LINE__ );
      auto& actions = Common::Service< Manager::ActionMgr >::ref();
      auto target = makeCombatTarget( parent );
      target->setPos( parent->getPos(), false );
      parent->addInRangeActor( target );
      parent->aggro( target );
      if( !actions.handleTargetedAction( *parent, 2477, parent->getId(), 0 ) )
        return fail( __LINE__ );
      auto hatch = parent->getCurrentAction();
      if( !hatch || hatch->getCastTime() != 4000 || instance.getActiveBNpcByLayoutId( 4725438 ) )
        return fail( __LINE__ );
      hatch->execute();
      unsigned brood = 0;
      for( const auto& [ id, child ] : instance.getBNpcs() )
        if( child->getLayoutId() == 4725438 && child->getMaxHp() == 3875 && child->hateListGetHighest() == target )
          ++brood;
      if( brood != 4 )
        return fail( __LINE__ );
      target->setPos( hornet->getPos(), false );
      hornet->addInRangeActor( target );
      hornet->aggro( target );
      if( !actions.handleTargetedAction( *hornet, 2482, target->getId(), 0, 480 ) )
        return fail( __LINE__ );
      auto sting = hornet->getCurrentAction();
      if( !sting || sting->getCastTime() != 4000 || !hornet->isAlive() )
        return fail( __LINE__ );
      sting->execute();
      if( hornet->isAlive() )
        return fail( __LINE__ );
      Logger::info( "Hullbreaker Isle corridor HP, Hatch and Final Sting passed" );
    }
    else if( contentId == 12 )
    {
      size_t count = 0;
      for( const auto& [ id, actor ] : instance.getBNpcs() )
      {
        if( !actor->isDungeonHazard() )
          continue;
        ++count;
        auto growth = Common::Service< Data::ExdData >::ref().getRow< Excel::ParamGrow >( actor->getLevel() );
        if( !growth || monsterBaseExp( *actor ) != growth->data().BaseExp )
          return fail( __LINE__ );
        if( !actor->hasFlag( Entity::Immobile ) || !actor->hasFlag( Entity::Untargetable ) ||
            actor->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
          return fail( __LINE__ );
      }
      if( count != 27 )
        return fail( __LINE__ );
      // All three actions are named Sand Pillar. Check both the source
      // and the per-actor cooldown, including the exact rearm boundary.
      auto hazard = [now]( uint32_t base, uint16_t action, uint32_t cooldown ) {
        auto trap = AI::DungeonHazard::find( 170, 1805, base );
        return trap.actionId == action && trap.ready( now, true ) &&
               !trap.ready( now + cooldown - 1, true ) && trap.ready( now + cooldown, true );
      };
      if( !hazard( 1565, 959, 9000 ) || !hazard( 1629, 956, 5600 ) || !hazard( 1630, 957, 1600 ) )
        return fail( __LINE__ );
      auto worm = instance.getActiveBNpcByLayoutId( 4301643 );
      auto spring = instance.getActiveBNpcByLayoutId( 4271546 );
      if( !worm || !spring )
        return fail( __LINE__ );
      auto target = makeCombatTarget( worm );
      target->setLevel( 50 );
      target->calculateStats();
      target->resetHp();
      target->setPos( worm->getPos(), false );
      worm->addInRangeActor( target );
      worm->update( now );
      auto pillar = worm->getCurrentAction();
      if( !pillar || pillar->getId() != 959 || !pillar->isAreaAttack() ||
          !pillar->coversPosition( target->getPos() ) || worm->hateListGetHighest() )
        return fail( __LINE__ );
      target->setPos( spring->getPos(), false );
      if( pillar->coversPosition( target->getPos() ) )
        return fail( __LINE__ );
      const auto hp = target->getHp();
      pillar->execute();
      resolveActionResults( 959 );
      if( pillar->isInterrupted() || target->getHp() != hp )
        return fail( __LINE__ );
      spring->addInRangeActor( target );
      spring->update( now );
      resolveActionResults( 953 );
      const auto after = target->getHp();
      spring->update( now + 1000 );
      resolveActionResults( 953 );
      if( after >= hp || target->getHp() != after || spring->hateListGetHighest() )
        return fail( __LINE__ );
      Logger::info( "Cutter's Cry 27 hazards, pillar dodge, spring damage and cooldown passed" );
    }
    else if( contentId == 5 )
    {
      // Test a corridor pack separately from the bosses skipped to by the shortcut.
      std::vector< Entity::BNpcPtr > pods;
      unsigned later = 0;
      for( const auto& [ id, mob ] : instance.getBNpcs() )
      {
        if( mob->getBNpcBaseId() != 573 )
          continue;
        if( mob->getMaxHp() != 369 || !mob->hasFlag( Entity::AutoAttackDisabled ) )
          return fail( __LINE__ );
        if( mob->getLayoutId() == 4249496 )
          pods.push_back( mob );
        else if( mob->getLayoutId() == 4249497 )
          ++later;
      }
      if( pods.size() != 4 || later != 15 )
        return fail( __LINE__ );
      {
        SimulationClock::Scope clock( now );
        auto visitor = makeCombatTarget( pods.front() );
        visitor->setPos( pods.front()->getPos(), false );
        instance.pushActor( visitor );
        auto& dungeon = instance.getDungeon();
        dungeon.update( now );
        for( auto& pod : pods )
          if( !pod->getCurrentAction() || pod->getCurrentAction()->getId() != 1040 ||
              pod->getCurrentAction()->getCastTime() != 15000 )
            return fail( __LINE__ );
        pods.front()->takeDamage( 369, false );
        for( unsigned i = 0; i < 155; ++i )
        {
          clock.advance( 100 );
          const auto tick = Common::Util::getTimeMs();
          for( auto& pod : pods )
            if( pod->isAlive() )
              pod->update( tick );
          dungeon.update( tick );
        }
        unsigned hatched = 0;
        for( const auto& [ id, mob ] : instance.getBNpcs() )
          if( mob->getLayoutId() == 4249491 && mob->isAlive() && mob->getMaxHp() == 1618 && mob->getAutoAttackId() == 872 )
            ++hatched;
        instance.removeActor( visitor );
        if( hatched != 3 )
          return fail( __LINE__ );
      }
      auto a = instance.getActiveBNpcByLayoutId( 4331322 );
      auto b = instance.getActiveBNpcByLayoutId( 4331323 );
      if( !a || !b || a->getAutoAttackId() != 872 || b->getAutoAttackId() != 872 ||
          a->getMaxHp() != 1618 || b->getMaxHp() != 1618 )
        return fail( __LINE__ );
      // Only the smaller hatchlings from Sow use the Burrs auto-attack.
      a = instance.createBNpcFromLayoutIdNoPush( 4030332, 808, Common::BNpcType::Enemy );
      b = instance.createBNpcFromLayoutIdNoPush( 4030332, 808, Common::BNpcType::Enemy );
      if( !a || !b || a == b )
        return fail( __LINE__ );
      instance.pushActor( a );
      instance.pushActor( b );
      if( a->getAutoAttackId() != 1041 || b->getAutoAttackId() != 1041 )
        return fail( __LINE__ );
      auto target = makeCombatTarget( a );
      target->setLevel( 50 );
      target->calculateStats();
      target->resetHp();
      target->setPos( a->getPos(), false );
      b->setPos( a->getPos(), false );
      a->addInRangeActor( target );
      b->addInRangeActor( target );
      for( auto& seedling : { a, b } )
      {
        seedling->setLastAttack( 0 );
        seedling->autoAttack( target );
      }
      resolveActionResults( 1041 );
      const auto burrs = target->getStatusEffectById( 303 );
      if( !burrs || burrs->getParam() != 2 || burrs->getTickEffect().second != 30 || burrs->getDuration() != 60000 )
      {
        Logger::error( "Burrs HP {}, stacks {}, potency {}, duration {}", target->getHp(), burrs ? burrs->getParam() : 0,
                       burrs ? burrs->getTickEffect().second : 0, burrs ? burrs->getDuration() : 0 );
        return fail( __LINE__ );
      }
      Logger::info( "Aurum Vale concurrent Seedling attacks shared one Burrs stack" );
    }
    else if( contentId == 14 )
    {
      auto mage = instance.getActiveBNpcByLayoutId( 3995253 );
      auto melee = instance.getActiveBNpcByLayoutId( 3995255 );
      if( !mage || !melee || mage->getAutoAttackId() || mage->getMaxHp() != 3013 || melee->getMaxHp() != 8611 )
        return fail( __LINE__ );
      auto target = makeCombatTarget( mage );
      target->setPos( mage->getPos(), false );
      mage->addInRangeActor( target );
      melee->aggro( target );
      Common::Service< Scripting::ScriptMgr >::ref().onInstanceUpdate( instance, now );
      auto cast = mage->getCurrentAction();
      if( !cast || cast->getId() != 1082 || !cast->getCastTime() )
        return fail( __LINE__ );
      const auto layout = 0x80000000u | mage->getLayoutId();
      if( instance.getActiveBNpcByLayoutId( layout ) )
        return fail( __LINE__ );
      cast->execute();
      auto add = instance.getActiveBNpcByLayoutId( layout );
      if( !add || add->getBNpcNameId() != 1685 || add->getMaxHp() != 8611 || add->getAutoAttackId() != 1461 ||
          add->hateListGetHighest() != target )
        return fail( __LINE__ );
      Logger::info( "Amdapor Keep linked caster and completed Void Call passed" );
    }
    else if( contentId == 17 )
    {
      for( auto layout : { 4392947u, 4579878u, 4375393u } )
      {
        auto mob = instance.getActiveBNpcByLayoutId( layout );
        if( !mob || mob->getMaxHp() != 10332 || mob->getAutoAttackId() != ( layout == 4392947 ? 872 : 870 ) )
          return fail( __LINE__ );
      }
      auto pudding = instance.getActiveBNpcByLayoutId( 4392980 );
      if( !pudding || pudding->getMaxHp() != 10332 )
        return fail( __LINE__ );
      auto target = makeCombatTarget( pudding );
      target->setPos( pudding->getPos(), false );
      pudding->addInRangeActor( target );
      pudding->aggro( target );
      const auto layout = 0x80000000u | pudding->getLayoutId();
      auto& actions = Common::Service< Manager::ActionMgr >::ref();
      if( !actions.handleTargetedAction( *pudding, 1666, pudding->getId(), 0 ) )
        return fail( __LINE__ );
      auto divide = pudding->getCurrentAction();
      if( !divide || !divide->getCastTime() || instance.getActiveBNpcByLayoutId( layout ) )
        return fail( __LINE__ );
      divide->execute();
      auto child = instance.getActiveBNpcByLayoutId( layout );
      if( !child || child->getMaxHp() != 3444 || child->getBNpcBaseId() != 2327 ||
          child->hateListGetHighest() != target )
        return fail( __LINE__ );
      Logger::info( "Pharos Sirius entrance packs and Divide passed" );
      auto crystal = instance.getActiveBNpcByLayoutId( 4378208 );
      auto cloud = instance.getActiveBNpcByLayoutId( 4391141 );
      if( !crystal || !crystal->isDungeonHazard() || crystal->getMaxHp() != 2778 ||
          !cloud || !cloud->isDungeonHazard() || cloud->getMaxHp() != 27780 )
        return fail( __LINE__ );
      target->setLevel( 50 );
      target->calculateStats();
      target->resetHp();
      target->setPos( crystal->getPos(), false );
      crystal->addInRangeActor( target );
      crystal->update( now );
      auto blast = crystal->getCurrentAction();
      if( !blast || blast->getId() != 1669 || !blast->coversPosition( target->getPos() ) )
        return fail( __LINE__ );
      blast->execute();
      crystal->setCurrentAction( nullptr );
      target->setPos( cloud->getPos(), false );
      crystal->update( now + 1100 );
      auto repeat = crystal->getCurrentAction();
      if( !repeat || repeat->getId() != 1669 || repeat->coversPosition( target->getPos() ) )
        return fail( __LINE__ );
      cloud->addInRangeActor( target );
      const auto hp = target->getHp();
      cloud->update( now );
      resolveActionResults( 1668 );
      if( target->getHp() >= hp || cloud->hateListGetHighest() )
        return fail( __LINE__ );
      auto bird = instance.getActiveBNpcByLayoutId( 4392443 );
      if( !bird || !bird->isDungeonHazard() || bird->getMaxHp() != 277800 )
        return fail( __LINE__ );
      target->resetHp();
      target->setPos( bird->getPos(), false );
      bird->addInRangeActor( target );
      bird->update( now );
      bird->update( now + 699 );
      if( !bird->isAlive() || target->getHp() != target->getMaxHp() )
        return fail( __LINE__ );
      bird->update( now + 700 );
      resolveActionResults( 1547 );
      if( bird->isAlive() || target->getHp() == target->getMaxHp() )
        return fail( __LINE__ );
      Logger::info( "Pharos Sirius double detonation, cloud damage and single swoop passed" );
    }
    else if( contentId == 18 )
    {
      auto revenant = instance.getActiveBNpcByLayoutId( 4518075 );
      auto coblyn = instance.getActiveBNpcByLayoutId( 4517707 );
      auto slime = instance.getActiveBNpcByLayoutId( 4519092 );
      if( !revenant || revenant->getMaxHp() != 8180 || revenant->getAutoAttackId() ||
          !coblyn || coblyn->getMaxHp() != 9470 || coblyn->getAutoAttackId() != 870 ||
          !slime || slime->getMaxHp() != 9470 || slime->getAutoAttackId() != 872 )
        return fail( __LINE__ );
      auto target = makeCombatTarget( revenant );
      target->setPos( revenant->getPos() + Common::Vector3{ 0.f, 0.f, 3.f }, false );
      instance.pushActor( target );
      revenant->face( target->getPos() );
      revenant->aggro( target );
      Common::Service< Scripting::ScriptMgr >::ref().onInstanceUpdate( instance, now );
      auto stone = revenant->getCurrentAction();
      if( !stone || stone->getId() != 970 || !stone->getCastTime() )
        return fail( __LINE__ );
      instance.removeActor( target );
      Logger::info( "Copperbell Hard corridor HP, auto-attacks and Stone passed" );
    }
    return true;
  }

  static bool testDutyMovies( InstanceContent& instance )
  {
    auto fail = [&]( int line ) {
      Logger::error( "Duty {} movie check failed at line {}", instance.getInstanceContentId(), line );
      return false;
    };
    auto& events = Common::Service< Manager::EventMgr >::ref();
    const auto director = instance.getDirectorId();
    auto first = Entity::make_Player();
    auto second = Entity::make_Player();
    first->setId( 0x1000000a );
    second->setId( 0x1000000b );
    for( auto player : { first, second } )
    {
      player->initInventory();
      player->setTerritoryId( instance.getGuId() );
      player->setTerritoryTypeId( instance.getTerritoryTypeId() );
      player->setIsLogin( false );
      player->setHp( 100 );
      player->setPos( instance.getEntrancePosition().first, false );
      if( !instance.bindPlayer( player->getId() ) )
        return fail( __LINE__ );
      instance.pushActor( player );
      player->setLoadingComplete( true );
    }
    auto now = Common::Util::getTimeMs();
    auto finish = [&]( Entity::Player& player ) {
      auto event = player.getEvent( director );
      if( !event || !event->isCutscene() || !event->acceptsReturn( 3 ) ||
          event->getEventType() != Event::EventHandler::GameProgress || event->getEventParam() != 1 )
        return fail( __LINE__ );
      events.handleReturnEventScene( player, director, 3, 0, 1, { 0 } );
      events.checkEvent( player, director );
      return !player.isInCutscene() && !player.getEventCount() && instance.isPlayerBound( player.getId() );
    };
    second->setLoadingComplete( false );
    instance.setState( InstanceContentState::DutyFinished );
    auto tick = [&] { instance.updateState( now += 100 ); };
    tick(); // Apply credit and start the loot timer before the movie.
    if( first->getEventCount() || second->getEventCount() )
      return fail( __LINE__ );
    tick();
    if( !finish( *first ) || second->getEventCount() )
      return fail( __LINE__ );
    second->setLoadingComplete( true );
    events.eventStart( *second, second->getId(), director, Event::EventHandler::GameProgress, 1, 0 );
    tick();
    if( first->getEventCount() || second->getEventCount() != 1 || second->isInCutscene() )
      return fail( __LINE__ );
    events.eventFinish( *second, director, 1 );
    tick();
    if( first->getEventCount() || !finish( *second ) )
      return fail( __LINE__ );
    tick();
    if( first->getEventCount() || second->getEventCount() || instance.getState() != InstanceContentState::DutyFinished )
      return fail( __LINE__ );
    instance.removeActor( first );
    instance.removeActor( second );
    Logger::info( "Duty {} scene 3 return, delayed viewer and no forced exit passed", instance.getInstanceContentId() );
    return true;
  }

  static bool testDutyMovieCatalog()
  {
    auto& exd = Common::Service< Data::ExdData >::ref();
    const auto movies = exd.getIdList< Excel::Cutscene >();
    auto& mgr = Common::Service< Manager::TerritoryMgr >::ref();
    const auto& conditions = exd.getRows< Excel::ContentFinderCondition >();
    size_t count = 0;
    for( const auto& [ id, duty ] : exd.getRows< Excel::InstanceContent >() )
    {
      const auto movie = World::dutyVictoryMovie( id );
      const bool expected = ( id >= 1 && id <= 45 ) || ( id >= 20001 && id <= 20040 && ( id < 20014 || id > 20016 ) );
      if( !expected )
      {
        if( movie )
          return false;
        continue;
      }
      if( !movie || std::find( movies.begin(), movies.end(), movie ) == movies.end() ||
          movie == duty->data().StartCutscene || duty->data().ClearMusic != 18 )
        return false;
      const auto intro = World::dutyBossIntro( id, {}, true );
      if( id <= 45 && id != 2 && id != 4 )
      {
        if( !intro.movie || !intro.music || intro.movie == movie || intro.movie == duty->data().StartCutscene ||
            std::find( movies.begin(), movies.end(), intro.movie ) == movies.end() )
          return false;
      }
      else if( intro.movie )
        return false;
      // Exercise the completion path even for duties without boss tests.
      auto row = std::find_if( conditions.begin(), conditions.end(), [ & ]( const auto& condition ) {
        return condition.second->data().InstanceContentId == id;
      } );
      auto zone = row != conditions.end() ? mgr.createInstanceContent( row->first ) : nullptr;
      if( !zone || !testDutyMovies( *zone->getAsInstanceContent() ) || !mgr.removeTerritoryInstance( zone->getGuId() ) )
      {
        Logger::error( "Duty {} movie check failed", id );
        return false;
      }
      ++count;
    }
    return count == 82 && World::dutyBossIntro( 37, "Tioman", true ).movie == 916 &&
           World::dutyBossIntro( 37, "Tioman", true ).music == 309 &&
           !World::dutyBossIntro( 37, "Raskovnik", false ).movie &&
           !World::dutyBossIntro( 15, "Colossus", false ).movie &&
           !World::dutyBossIntro( 15, "MagitekArmor", false ).movie &&
           World::dutyBossIntro( 15, "Livia", true ).movie == 275 && World::dutyVictoryMovie( 15 ) == 277 &&
           World::dutyBossIntro( 38, "Ascians", false ).movie == 900 &&
           World::dutyBossIntro( 38, "AscianPrime", true ).movie == 901 &&
           World::dutyVictoryMovie( 2 ) == 27 && World::dutyVictoryMovie( 4 ) == 176 &&
           World::dutyVictoryMovie( 37 ) == 917 && World::dutyVictoryMovie( 39 ) == 919 &&
           World::dutyVictoryMovie( 20027 ) == 672 && World::dutyVictoryMovie( 20013 ) == 404;
  }

  static bool testPalaceFloorOne()
  {
    auto& mgr = Common::Service< Manager::TerritoryMgr >::ref();
    auto origin = mgr.getTerritoryByTypeId( 129 );
    if( !origin )
      return false;
    auto player = Entity::make_Player();
    player->initInventory();
    player->setId( 0x10000009 );
    player->setLookAt( Common::CharaLook::Tribe, 1 );
    player->setClassJob( Common::ClassJob::Lancer );
    player->setLevel( 20 );
    equipAdventurer( *player, { 1821 } );
    player->setHp( 345 );
    player->setTerritoryId( origin->getGuId() );
    player->setTerritoryTypeId( 129 );
    const Common::Vector3 home{ -84.f, 18.f, 20.f };
    auto cap = make_Item( 2672, 1 );
    cap->setDurability( 17625 );
    player->updateContainer( Common::GearSet0, Common::Head, cap );
    player->setPos( home, false );
    player->setIsLogin( false );
    player->setConnected( true );
    player->setLoadingComplete( true );
    origin->pushActor( player );
    auto transfer = [&] {
      auto& tasks = Common::Service< Manager::TaskMgr >::ref();
      const auto tick = Common::Util::getTimeMs();
      tasks.update( tick );
      tasks.update( tick + 1100 );
      if( !Common::Service< Manager::WarpMgr >::ref().finishWarp( *player ) )
        return false;
      player->setLoadingComplete( true );
      player->setIsLogin( false );
      return true;
    };
    if( !Palace::handleCommand( *player, "!palace" ) || !transfer() )
    {
      Logger::error( "Palace entry transfer failed" );
      return false;
    }
    auto zone = mgr.getTerritoryByGuId( player->getTerritoryId() );
    auto floor = zone ? zone->getAsInstanceContent() : nullptr;
    if( !floor || floor->getInstanceContentId() != 60001 || floor->getTerritoryTypeId() != 561 ||
        !player->hasCondition( Common::PlayerCondition::DeepDungeon ) )
      return false;
    auto passage = floor->getEObjByName( "PalaceFloorOne_Passage" );
    if( !passage || !passage->getPermissionInvisibility() )
      return false;
    auto now = Common::Util::getTimeMs();
    auto update = [&] { floor->onUpdate( now += 100 ); };
    auto guard = [&] { return floor->getActiveBNpcByEntityId( floor->getCustomVar( Palace::Guard ) ); };
    auto fail = [&]( int line ) {
      Logger::error( "Palace Floor 1 failed at line {}, state {}, kills {}", line,
                     static_cast< int >( floor->getState() ), floor->getCustomVar( Palace::Kills ) );
      return false;
    };
    const auto xp = player->getCurrentExp();
    const auto route = floor->getCustomVar( Palace::Route );
    if( player->isDirectorInitialized() ) return fail( __LINE__ );
    update();
    if( guard() ) return fail( __LINE__ );
    floor->onInitDirector( *player );
    update();
    now += 1500;
    update();
    if( floor->getState() != DutyInProgress || !guard() || route >= Palace::RouteCount )
      return fail( __LINE__ );
    auto first = guard();
    auto open = [&]( uint32_t i ) {
      auto chest = floor->getEObjByName( Palace::cofferName( i ) );
      if( !chest ) return false;
      floor->onTalk( *player, 0, chest->getId() );
      return chest->getPermissionInvisibility() != 0;
    };
    // Validate the live roll, then pin the rewards needed by the command checks below.
    auto prepareCoffers = [&] {
      constexpr uint32_t rewards[] = { Palace::Sight, Palace::Arm, Palace::Strength,
                                       Palace::Armor, Palace::Steel, Palace::Arm };
      for( uint32_t i = 0; i < Palace::NormalCount; ++i )
      {
        const auto key = floor->getCustomVar( Palace::RewardBase + i );
        if( i % 2 ? ( key != Palace::Arm && key != Palace::Armor )
                  : ( key != Palace::Sight && key != Palace::Strength && key != Palace::Steel ) )
          return false;
        floor->setCustomVar( Palace::RewardBase + i, rewards[ i ] );
      }
      return true;
    };
    if( !prepareCoffers() || open( 2 ) || !open( 0 ) || !open( 0 ) || floor->getCustomVar( Palace::Sight ) != 1 ||
        !Palace::handleCommand( *player, "!palace open" ) || floor->getCustomVar( Palace::Arm ) != 1 )
      return fail( __LINE__ );
    const auto director = floor->getDirectorId();
    floor->onEventHandlerOrder( *player, director + 1, 0x10000001, 1, 0, 0 );
    floor->onEventHandlerOrder( *player, director, 0x10000001, 257, 0, 0 );
    if( floor->getCustomVar( Palace::Sight ) != 1 || floor->getCustomVar( Palace::SightActive ) )
      return fail( __LINE__ );
    floor->onEventHandlerOrder( *player, director, 0x10000001, 1, 0, 0 );
    if( floor->getCustomVar( Palace::Sight ) ||
        !floor->getCustomVar( Palace::SightActive ) || !floor->getDungeon().getLootRights( *player ).empty() )
      return fail( __LINE__ );
    for( auto room : Palace::Routes[ route ] )
      if( !( floor->getCustomVar( Palace::SeenRooms ) & ( 1u << room ) ) )
        return fail( __LINE__ );
    if( !Palace::handleCommand( *player, "!palace move" ) || !transfer() ||
        std::abs( Common::Util::distance( player->getPos(), first->getPos() ) - 6.f ) > 0.1f )
      return fail( __LINE__ );
    player->die();
    update();
    now += 12000;
    update();
    if( floor->getState() != DutyReset || floor->getActiveBNpcByEntityId( first->getId() ) ||
        !passage->getPermissionInvisibility() )
      return fail( __LINE__ );
    update();
    now += 3000;
    update();
    if( !transfer() || !player->isAlive() || cap->getDurability() != 17625 ||
        Common::Util::distance( player->getPos(), floor->getEntrancePosition().first ) > 0.1f )
      return fail( __LINE__ );
    now += 5000;
    update();
    if( floor->getState() != DutyInProgress || floor->getCustomVar( Palace::Route ) != route ||
        !guard() || guard() == first )
      return fail( __LINE__ );
    if( !prepareCoffers() || floor->getCustomVar( Palace::Arm ) || floor->getCustomVar( Palace::SightActive ) ||
        floor->getCustomVar( Palace::Opened ) || floor->getEObjByName( Palace::cofferName( 0 ) )->getPermissionInvisibility() )
      return fail( __LINE__ );
    for( uint32_t i = 0; i < Palace::GuardCount; ++i )
    {
      const auto pos = Palace::cofferPosition( route, i * 2 );
      player->setPos( { pos.x, pos.y, pos.z }, false );
      if( !open( 2 * i ) || !open( 2 * i + 1 ) )
        return fail( __LINE__ );
      if( i == 1 && ( !Palace::handleCommand( *player, "!palace use strength" ) ||
                      !floor->getCustomVar( Palace::StrengthUntil ) || !floor->getCustomVar( Palace::Armor ) ) )
        return fail( __LINE__ );
      if( i == 2 && ( !Palace::handleCommand( *player, "!palace use steel" ) ||
                      !floor->getCustomVar( Palace::SteelUntil ) || floor->getCustomVar( Palace::Arm ) != 2 ||
                      !floor->getDungeon().getLootRights( *player ).empty() ) )
        return fail( __LINE__ );
      auto enemy = guard();
      if( !enemy || !enemy->isAlive() || enemy->getHp() != 100 + i * 25 ||
          enemy->getLayoutId() != Palace::FirstGuardLayout + i ||
          !passage->getPermissionInvisibility() || floor->getState() != DutyInProgress )
        return fail( __LINE__ );
      player->setPos( enemy->getPos(), false );
      enemy->aggro( player );
      enemy->takeDamage( enemy->getHp(), false );
      update();
      if( floor->getCustomVar( Palace::Kills ) != i + 1 || player->getCurrentExp() != xp )
        return fail( __LINE__ );
    }
    if( passage->getPermissionInvisibility() || guard() )
      return fail( __LINE__ );
    player->setPos( passage->getPos(), false );
    update();
    if( floor->getState() != DutyFinished || floor->getExpireValue() > 10 ||
        player->getCurrentExp() != xp || player->getLevel() != 20 )
      return fail( __LINE__ );
    floor->setExpireValue( 0 );
    update();
    if( !transfer() || floor->isPlayerBound( player->getId() ) || player->hasCondition( Common::PlayerCondition::DeepDungeon ) ||
        player->getTerritoryId() != origin->getGuId() ||
        Common::Util::distance( player->getPos(), home ) > 0.1f )
      return fail( __LINE__ );
    mgr.removeTerritoryInstance( floor->getGuId() );
    auto reenter = [&] {
      if( !Palace::handleCommand( *player, "!palace" ) || !transfer() )
        return false;
      auto destination = mgr.getTerritoryByGuId( player->getTerritoryId() );
      floor = destination ? destination->getAsInstanceContent() : nullptr;
      if( !floor || floor->getCustomVar( Palace::Kills ) )
        return false;
      floor->onInitDirector( *player );
      update();
      now += 1500;
      update();
      return floor->getState() == DutyInProgress && guard() && guard()->isAlive();
    };
    if( !reenter() )
      return false;
    const auto newRoute = floor->getCustomVar( Palace::Route );
    const auto mineSite = floor->getCustomVar( Palace::TrapSite0 );
    const auto weakSite = floor->getCustomVar( Palace::TrapSite1 );
    if( floor->getCustomVar( Palace::TrapKind0 ) == floor->getCustomVar( Palace::TrapKind1 ) )
      return fail( __LINE__ );
    floor->setCustomVar( Palace::TrapKind0, static_cast< uint32_t >( Palace::TrapKind::Mine ) );
    floor->setCustomVar( Palace::TrapKind1, static_cast< uint32_t >( Palace::TrapKind::Weakness ) );
    if( mineSite >= Palace::TrapSiteCount || weakSite >= Palace::TrapSiteCount ||
        mineSite / Palace::SitesPerRoom == weakSite / Palace::SitesPerRoom )
      return fail( __LINE__ );
    const auto mine = Palace::trapPosition( newRoute, static_cast< uint32_t >( mineSite ) );
    const auto bronze = Palace::cofferPosition( newRoute, Palace::NormalCount );
    floor->setCustomVar( Palace::MimicIndex, Palace::NormalCount );
    auto originalGuard = guard();
    player->setPos( { bronze.x, bronze.y, bronze.z }, false );
    if( !open( Palace::NormalCount ) ) return fail( __LINE__ );
    update();
    auto mimic = floor->getActiveBNpcByEntityId( floor->getCustomVar( Palace::Mimic ) );
    if( !mimic || mimic == originalGuard || mimic->getLayoutId() != Palace::MimicLayout )
      return fail( __LINE__ );
    player->setPos( { mine.x, mine.y, mine.z }, false );
    const auto beforeMine = player->getHp();
    update();
    if( beforeMine < 2 || !player->isAlive() || player->getHp() != beforeMine - beforeMine * 4 / 5 ||
        floor->getCustomVar( Palace::Triggered ) != 1 )
    {
      Logger::error( "Palace mine HP {} -> {} (max {}), traps {}, route {}, at {} {} {}, guard HP {}, mimic HP {}",
                     beforeMine, player->getHp(), player->getMaxHp(), floor->getCustomVar( Palace::Triggered ),
                     newRoute, player->getPos().x, player->getPos().y, player->getPos().z,
                     originalGuard->getHp(), mimic->getHp() );
      return fail( __LINE__ );
    }
    mimic->takeDamage( mimic->getHp(), false );
    update();
    if( floor->getCustomVar( Palace::Mimic ) || guard() != originalGuard || floor->getCustomVar( Palace::Kills ) ||
        player->getCurrentExp() != xp || !floor->getDungeon().getLootRights( *player ).empty() )
      return fail( __LINE__ );
    player->setHp( beforeMine );
    // A second chat command in the same tick must not replace the exit warp.
    if( !Palace::handleCommand( *player, "!palace leave" ) || !Palace::handleCommand( *player, "!palace move" ) ||
        !transfer() || guard() || player->getTerritoryId() != origin->getGuId() ||
        Common::Util::distance( player->getPos(), home ) > 0.1f )
      return fail( __LINE__ );
    mgr.removeTerritoryInstance( floor->getGuId() );
    if( !reenter() )
      return false;
    // The smoke fixture has no save directory. Exercise all nine intra-duty
    // warps with the real actor, script and WarpMgr, keeping file tests separate.
    floor->setCustomVar( Palace::SetStart, 1 );
    floor->setCustomVar( Palace::Strength, 2 );
    floor->setCustomVar( Palace::TrapKind0, static_cast< uint32_t >( Palace::TrapKind::Luring ) );
    floor->setCustomVar( Palace::TrapKind1, static_cast< uint32_t >( Palace::TrapKind::Impeding ) );
    for( uint32_t slot = 0; slot < 2; ++slot )
    {
      const auto site = Palace::trapPosition( floor->getCustomVar( Palace::Route ),
                                              floor->getCustomVar( Palace::TrapSite0 + slot ) );
      player->setPos( { site.x, site.y, site.z }, false );
      update();
    }
    if( !player->hasStatusEffect( 6 ) || !player->hasStatusEffect( 7 ) )
      return fail( __LINE__ );
    for( uint32_t j = 0; j < Palace::LureCount; ++j )
    {
      auto enemy = floor->getActiveBNpcByEntityId( floor->getCustomVar( Palace::Lure0 + j ) );
      if( !enemy || enemy->getLayoutId() != Palace::FirstLureLayout + j )
        return fail( __LINE__ );
      enemy->takeDamage( enemy->getHp(), false );
    }
    update();
    if( floor->getCustomVar( Palace::Kills ) || player->getCurrentExp() != xp ||
        !floor->getDungeon().getLootRights( *player ).empty() )
      return fail( __LINE__ );
    auto setPassage = floor->getEObjByName( "PalaceFloorOne_Passage" );
    uint32_t previousRoute = Palace::RouteCount;
    for( uint32_t n = 1; n <= Palace::FloorsPerSet; ++n )
    {
      if( floor->getState() != DutyInProgress || floor->getCustomVar( Palace::FloorNumber ) != n ||
          floor->getCustomVar( Palace::Strength ) != 2 || floor->getCustomVar( Palace::Kills ) ||
          !setPassage->getPermissionInvisibility() )
        return fail( __LINE__ );
      const auto current = floor->getCustomVar( Palace::Route );
      const auto required = n == 10 ? 1u : 3u;
      if( current == previousRoute || current >= Palace::RouteCount ) return fail( __LINE__ );
      previousRoute = current;
      const auto& exit = Palace::target( current, required );
      if( setPassage->getPos().x != exit.x || setPassage->getPos().z != exit.z ) return fail( __LINE__ );
      for( uint32_t i = 0; i < required; ++i )
      {
        auto enemy = guard();
        if( !enemy || !enemy->isAlive() ) return fail( __LINE__ );
        if( n == 10 && ( enemy->getBNpcNameId() != 4986 || enemy->getBNpcBaseId() != 58 ||
                         enemy->getHp() != 420 || !floor->getEObjByName( Palace::cofferName( 0 ) )->getPermissionInvisibility() ) )
          return fail( __LINE__ );
        enemy->takeDamage( enemy->getHp(), false );
        update();
      }
      if( setPassage->getPermissionInvisibility() ) return fail( __LINE__ );
      player->setPos( setPassage->getPos(), false );
      update();
      if( player->hasStatusEffect( 6 ) || player->hasStatusEffect( 7 ) )
        return fail( __LINE__ );
      if( n < Palace::FloorsPerSet && ( !transfer() || player->getTerritoryId() != floor->getGuId() ||
          Common::Util::distance( player->getPos(), floor->getEntrancePosition().first ) > 0.1f ) )
        return fail( __LINE__ );
    }
    if( floor->getState() != DutyFinished || player->getCurrentExp() != xp ) return fail( __LINE__ );
    floor->setExpireValue( 0 );
    update();
    if( !transfer() || player->getTerritoryId() != origin->getGuId() ) return fail( __LINE__ );
    mgr.removeTerritoryInstance( floor->getGuId() );
    Logger::info( "Palace Luring, Impeding, nine layout changes, passage warps and Deathgaze clear passed" );
    if( !reenter() ) return false;
    player->setConnected( false );
    floor->removeActor( player );
    if( floor->isPlayerBound( player->getId() ) || guard() )
      return fail( __LINE__ );
    mgr.removeTerritoryInstance( floor->getGuId() );
    player->setLoadingComplete( false );
    player->setConnected( true );
    if( !mgr.joinWorld( *player ) || player->getTerritoryId() != origin->getGuId() ||
        Common::Util::distance( player->getPos(), home ) > 0.1f || player->getCurrentExp() != xp ||
        player->getItemAt( Common::GearSet0, Common::Head ) != cap || cap->getDurability() != 17625 )
      return fail( __LINE__ );
    player->setConnected( false );
    origin->removeActor( player );
    Logger::info( "Palace Floor 1 entry, wipe, three kills, return, mimic, landmine, abort and reconnect passed" );
    return true;
  }

  bool testEncounterInstances()
  {
    if( !testDutyMovieCatalog() )
    {
      Logger::error( "Duty ending movie catalog does not match the client" );
      return false;
    }
    using namespace Sapphire::World::Encounter;
    const bool arrLate = std::getenv( "XIV_ARR_LATE_TEST_ONLY" ) != nullptr;
    const bool heavensward = std::getenv( "XIV_HW_MSQ_TEST_ONLY" ) != nullptr;
    const bool sastashaHard = std::getenv( "XIV_SASTASHA_HARD_TEST_ONLY" ) != nullptr;
    const bool qarnHard = std::getenv( "XIV_QARN_HARD_TEST_ONLY" ) != nullptr;
    const bool castrum = std::getenv( "XIV_CASTRUM_TEST_ONLY" ) != nullptr;
    if( !castrum && !arrLate && !qarnHard && !sastashaHard && !heavensward && !testPalaceFloorOne() )
    {
      Logger::error( "Palace Floor 1 instance check failed" );
      return false;
    }
    auto& mgr = Common::Service< Manager::TerritoryMgr >::ref();
    for( const auto contentId : { 5u, 14u, 10u, 17u, 18u, 19u, 20u, 21u, 22u, 23u, 24u, 25u, 26u, 28u, 29u, 30u, 20013u, 20027u, 20008u, 20009u, 20010u, 1u, 2u, 3u, 4u, 6u, 8u, 10001u, 10002u, 10003u, 10005u, 10006u, 10007u, 10008u, 20001u, 20002u,
                             10011u, 10012u, 10013u, 10014u, 12u, 11u, 13u, 20003u, 20007u, 15u, 16u,
                             9u, 27u, 32u, 34u, 37u, 39u, 10004u, 10009u, 10010u, 20004u, 20005u, 20006u, 20019u, 20020u, 20011u, 20017u, 20022u, 20024u, 20028u, 20029u, 20031u, 20033u, 31u, 38u, 20035u } )
    {
      if( arrLate && contentId != 29 && contentId != 30 && contentId != 20013 && contentId != 20027 )
        continue;
      if( ( castrum && contentId != 15 ) || ( qarnHard && contentId != 26 ) || ( sastashaHard && contentId != 28 ) )
        continue;
      if( heavensward && contentId != 31 && contentId != 38 && contentId != 20035 )
        continue;
      InstanceContentPtr pInstance;
      for( const auto& [ id, pCondition ] : Common::Service< Data::ExdData >::ref().getRows< Excel::ContentFinderCondition >() )
      {
        if( pCondition->data().InstanceContentId != contentId )
          continue;
        if( auto pZone = mgr.createInstanceContent( id ) )
          pInstance = pZone->getAsInstanceContent();
        if( contentId == 12 || contentId == 14 || contentId == 5 || contentId == 17 || contentId == 18 || contentId == 23 || contentId == 24 || contentId == 25 )
        {
          auto traps = mgr.createInstanceContent( id );
          if( !traps || !testDungeonEnemies( *traps->getAsInstanceContent(), contentId ) )
            return false;
        }
        if( contentId == 3 && !testCopperbellBossStarts( id ) )
        {
          Logger::error( "Copperbell boss start test failed" );
          return false;
        }
        break;
      }
      if( !pInstance )
        return false;

      const auto music = pInstance->getInstanceConfiguration()->data().Music;
      const std::vector< uint32_t > start{ music, 0, 14400, 0, 0, 0, pInstance->getOptionFlags() };
      if( pInstance->getEntrySceneParams( false ) != start ||
          ( contentId == 4 && music != 0 ) || ( contentId == 10006 && music != 40 ) ||
          ( contentId == 20001 && music != 120 ) || ( contentId == 20002 && music != 157 ) )
        return false;
      if( contentId == 4 )
      {
        pInstance->setCurrentBGM( 37 );
        const std::vector< uint32_t > rejoin{ 37, 0, 14400, 0, 0, 0, pInstance->getOptionFlags(), pInstance->getExpireValue() };
        if( pInstance->getEntrySceneParams( true ) != rejoin )
          return false;
        pInstance->setCurrentBGM( music );
      }

      const auto [ startPos, heading ] = pInstance->getEntrancePosition();
      const auto dx = std::sin( heading ), dz = std::cos( heading );
      Logger::info( "Duty {} entrance ({:.1f}, {:.1f}) faces ({:.2f}, {:.2f})",
                    contentId, startPos.x, startPos.z, dx, dz );
      if( !std::isfinite( heading ) ||
          ( ( contentId == 20002 || contentId == 20005 ) && dz > -0.99f ) ||
          ( ( contentId == 20001 || contentId == 20004 ) && dx < 0.99f ) ||
          ( ( contentId == 20003 || contentId == 20006 ) && ( dz > -0.98f || startPos.z < 13.f ) ) ||
          ( contentId == 10002 && dx > -0.8f ) ||
          ( contentId == 1 && dx < 0.99f ) || ( contentId == 6 && dx > -0.99f ) ||
          ( contentId == 11 && dz > -0.9f ) || ( contentId == 9 && dx < 0.8f ) )
        return false;

      // Check the physical lock independently of the interaction marker. The
      // latter is more than ten yalms away in Castrum Meridianum.
      const auto entrance = pInstance->getEObjByName( "Entrance" );
      const auto circle = pInstance->getStartCircle();
      const auto group = entrance ? Common::Service< InstanceObjectCache >::ref().getSharedGroup(
        pInstance->getTerritoryTypeId(), entrance->getBoundInstanceId() ) : nullptr;
      if( !group || !circle )
      {
        Logger::error( "Duty {} missing starting circle", contentId );
        return false;
      }
      const auto& origin = group->header.Transformation.Translation;
      const Common::Vector3 center{ origin.x, origin.y, origin.z };
      auto entrant = Entity::make_Player();
      entrant->setId( 0x10000003 );
      entrant->setTerritoryId( pInstance->getGuId() );
      entrant->setTerritoryTypeId( pInstance->getTerritoryTypeId() );
      pInstance->movePlayerToEntrance( *entrant );
      if( Common::Util::distance( startPos, center ) > 0.01f ||
          Common::Util::distance( entrant->getPos(), center ) > 0.01f ||
          !circle->contains( center ) || circle->contains( center + Common::Vector3{ circle->radius + 0.1f, 0.f, 0.f } ) )
        return false;
      if( auto nav = pInstance->getNaviProvider() )
      {
        CompanionNavigation formation( nav );
        for( size_t slot = 0; slot < 7; ++slot )
        {
          const auto landing = formation.placeAtStart( slot, center, circle->radius );
          if( !circle->contains( landing ) || std::abs( landing.y - center.y ) > 2.f )
          {
            Logger::error( "Duty {} initial placement failed for slot {}", contentId, slot );
            return false;
          }
        }
      }
      // Shared field maps contain several entrance objects.
      static const std::map< uint32_t, uint32_t > guildhestEntrances{
        { 10002, 4138424 }, { 10003, 4138489 }, { 10006, 4138602 },
        { 10007, 4138622 }, { 10008, 4138434 }
      };
      if( auto it = guildhestEntrances.find( contentId ); it != guildhestEntrances.end() )
      {
        if( entrance->getInstanceId() != it->second )
        {
          Logger::error( "Guildhest {} did not start at layout {}", contentId, it->second );
          return false;
        }
        Logger::info( "Guildhest {} entry and reset matched layout {}", contentId, it->second );
      }

      const std::map< uint32_t, std::string > routes = {
        { 1, "totorak" }, { 2, "tamtara" }, { 3, "copperbell" },
        { 6, "haukke" }, { 8, "brayflox" }, { 20002, "navel" },
        { 9, "theSunkenTempleofQarn" },
        { 12, "cuttersCry" },
        { 11, "stoneVigil" },
        { 13, "dzemaelDarkhold" },
        { 20003, "howlingEye" },
        { 20007, "capeWestwind" },
        { 15, "castrumMeridianum" },
        { 16, "thePraetorium" },
        { 27, "snowcloak" },
        { 29, "amdaporKeepHard" },
        { 30, "theWanderersPalaceHard" },
        { 20013, "ultimasBane" },
        { 20027, "urthsFount" },
        { 32, "theKeeperoftheLake" },
        { 34, "theVault" },
        { 37, "sohmAl" },
        { 39, "theAery" },
        { 10002, "underTheArmor" },
        { 10003, "enemyStrongholds" },
        { 10004, "heroontheHalfshell" },
        { 10005, "pullingPoisonPosies" },
        { 10006, "stingingBack" },
        { 10007, "allsWell" },
        { 10008, "flickingSticks" },
        { 10009, "morethanaFeeler" },
        { 10010, "annoyTheVoid" },
        { 10011, "shadowAndClaw" },
        { 10012, "longLiveTheQueen" },
        { 10013, "wardUp" },
        { 10014, "solemnTrinity" },
        { 5, "theAurumVale" },
        { 10, "theWanderersPalace" },
        { 14, "amdaporKeep" },
        { 17, "pharosSirius" },
        { 18, "copperbellMinesHard" },
        { 19, "haukkeManorHard" },
        { 20, "brayfloxsLongstopHard" },
        { 21, "halataliHard" },
        { 22, "theLostCityofAmdapor" },
        { 23, "hullbreakerIsle" },
        { 24, "theTamTaraDeepcroftHard" },
        { 25, "theStoneVigilHard" },
        { 26, "theSunkenTempleofQarnHard" },
        { 28, "sastashaHard" },
        { 20008, "theBowlofEmbersExtreme" },
        { 20009, "theNavelExtreme" },
        { 20010, "theHowlingEyeExtreme" },
        { 20019, "relicChimera" },
        { 20020, "relicHydra" },
        { 20004, "theBowlofEmbersHard" },
        { 20005, "theNavelHard" },
        { 20006, "theHowlingEyeHard" },
        { 20011, "thornmarchHard" },
        { 20017, "theWhorleaterHard" },
        { 20022, "theStrikingTreeHard" },
        { 20024, "akhAfahAmphitheatreHard" },
        { 20028, "theStepsofFaith" },
        { 20029, "theChrysalis" },
        { 20031, "thokastThokHard" },
        { 20033, "theLimitlessBlueHard" },
        { 31, "theGreatGubalLibrary" },
        { 38, "theAetherochemicalResearchFacility" },
        { 20035, "theSingularityReactor" }
      };
      if( auto it = routes.find( contentId ); it != routes.end() )
      {
        if( !testDungeon( *pInstance, it->second ) )
          return false;
        if( castrum || sastashaHard || qarnHard || ( arrLate && contentId == 20027 ) )
          return true;
        if( contentId == 9 )
        {
          auto retry = mgr.createInstanceContent( 9 );
          if( !retry || !testDungeon( *retry->getAsInstanceContent(), it->second, false ) )
            return false;
        }
      }
      else if( contentId == 10001 )
      {
        if( !testDungeon( *pInstance, "enemyParties" ) )
          return false;
      }
      else if( contentId == 4 )
      {
        try
        {
          if( !testSastashaClams( *pInstance ) || !testSastashaProgression( *pInstance ) )
            return false;
        } catch( const std::exception& e )
        {
          Logger::error( "Sastasha progression failed: {}", e.what() );
          return false;
        }
      }
      else
      {
        auto pEncounter = pInstance->getControllerEncounter();
        if( !pEncounter )
          return false;
        auto pHelper = pEncounter->getBNpc( 4126284 );
        auto pBoss = pEncounter->getBNpc( 4126276 );
        if( !pHelper || !pBoss || pHelper->getSubActorCount() != 19 || pBoss->getSubActorCount() ||
            pHelper->getHp() != 445 || pHelper->getMaxHp() != 445 ||
            !pHelper->hasFlag( Entity::Invisible ) || pEncounter->getBNpc( 4126281 ) || pBoss->getMaxHp() != 13884 )
          return false;
        auto viewer = Entity::make_Player();
        viewer->setId( 0x10000003 );
        NpcSpawnPacket helperSpawn( *pHelper, *viewer );
        std::set< uint32_t > helperIds{ pHelper->getId() };
        std::set< uint8_t > spawnSlots{ helperSpawn.data().Index };
        if( helperSpawn.data().ParentId || helperSpawn.data().PermissionInvisibility ||
            helperSpawn.data().ContentId != pInstance->getDirectorId() )
          return false;
        for( const auto& child : pHelper->getSubActors() )
        {
          NpcSpawnPacket packet( *pHelper, *viewer, &child );
          if( !child.actorId || packet.getSourceActor() != child.actorId || !helperIds.insert( child.actorId ).second ||
              !spawnSlots.insert( packet.data().Index ).second || packet.data().ParentId || packet.data().PermissionInvisibility ||
              packet.data().Flag != 8 || packet.data().ActiveType != 1 || packet.data().HpMax != 445 ||
              packet.data().LayoutId != 4126284 || packet.data().ContentId != pInstance->getDirectorId() )
            return false;
        }
        pHelper->despawn( viewer );
        for( auto id : helperIds )
          if( viewer->hasSpawnedActor( id ) )
            return false;
        if( helperSpawn.data().ActiveType != 1 || helperSpawn.data().HpMax != 445 ||
            !( helperSpawn.data().Flag & 8 ) || NpcSpawnPacket( *pBoss, *viewer ).data().ActiveType != 3 )
          return false;
        auto pNail = pEncounter->spawnParticipant( 4126281 );
        if( !pNail || pNail->getMaxHp() != 1780 || pNail->getHp() != 1780 || pNail != pEncounter->spawnParticipant( 4126281 ) )
          return false;
        pEncounter->start();
        if( !pEncounter->isPriorityTarget( *pNail ) || pEncounter->isPriorityTarget( *pBoss ) )
          return false;
        // Check the actual cast packets for both plume schedules.
        auto pTimeline = pEncounter->getTimelinePack();
        const auto original = pHelper->getPos();
        const auto now = Common::Util::getTimeMs();
        std::set< uint32_t > casters;
        std::vector< Action::ActionPtr > plumes;
        const auto helperNames = pTimeline->getSubActorNames( 4126284 );
        auto checkPlumes = [&]( const char* phase, uint64_t start, size_t count ) {
          pTimeline->requestPhaseTransition( "Ifrit (LID 4126284)", phase );
          pTimeline->update( start );
          pTimeline->update( start + 150 );
          std::set< uint32_t > results;
          std::set< std::pair< uint16_t, uint16_t > > positions;
          for( const auto& name : helperNames )
          {
            auto pChild = pHelper->getSubActor( name );
            if( !pChild )
              return false;
            if( !pChild->pAction )
              continue;
            ActorCastPacket cast( *pChild->pAction );
            if( pChild->pAction->getId() != 734 || cast.getSourceActor() != pChild->actorId || cast.data().Target != pChild->actorId ||
                cast.data().CastTime <= 0.f || cast.data().TargetPos[ 0 ] != Common::Util::floatToUInt16( pChild->pos.x ) ||
                cast.data().TargetPos[ 2 ] != Common::Util::floatToUInt16( pChild->pos.z ) ||
                !positions.emplace( cast.data().TargetPos[ 0 ], cast.data().TargetPos[ 2 ] ).second ||
                !casters.insert( cast.getSourceActor() ).second ||
                pChild->pAction->getPos().x != pChild->pos.x || pChild->pAction->getPos().z != pChild->pos.z )
            {
              Logger::error( "Missing or misplaced plume {}", name );
              return false;
            }
            plumes.push_back( pChild->pAction );
            results.insert( pChild->pAction->getResultId() );
          }
          return results.size() == count && positions.size() == count;
        };
        if( !checkPlumes( "Plumes In", now, 4 ) )
          return false;
        pHelper->cancelSubActors();
        for( const auto& cast : plumes )
          if( !cast->isInterrupted() )
            return false;
        plumes.clear();
        casters.clear();
        if( !checkPlumes( "Plumes Out", now + 300, 8 ) || pHelper->getCurrentAction() || pHelper->getPos().x != original.x || pHelper->getPos().z != original.z ||
            !pBoss->hasFlag( Entity::Immobile ) || pBoss->getAgentId() != -1 )
          return false;
        pBoss->removeFlag( Entity::Immobile );
        if( pInstance->getNaviProvider() && pBoss->getAgentId() == -1 )
          return false;
        pBoss->setFlag( Entity::Immobile );
        if( pBoss->getAgentId() != -1 )
          return false;
        pEncounter->reset();
        for( const auto& plume : plumes )
          if( !plume->isInterrupted() || !casters.count( plume->getCastActorId() ) )
            return false;
        for( const auto& name : helperNames )
          if( pHelper->getSubActor( name )->pAction )
            return false;
        Logger::info( "Ifrit inner and outer plume packet positions and all twelve interruptions passed" );
        auto pReplacement = pEncounter->getBNpc( 4126284 );
        if( pInstance->getActiveBNpcByEntityId( pHelper->getId() ) || pEncounter->getBNpc( 4126281 ) ||
            !pReplacement || pReplacement->getMaxHp() != 445 || pReplacement->getSubActorCount() != 19 ||
            helperIds.count( pReplacement->getId() ) )
          return false;
        // Leave the Nail alive. Isolate the deadline and Hellfire from melee attacks.
        SimulationClock::Scope clock( Common::Util::getTimeMs() );
        auto& tasks = Common::Service< Manager::TaskMgr >::ref();
        auto player = Entity::make_Player();
        player->initInventory();
        player->setId( 0x10000004 );
        player->setClassJob( Common::ClassJob::Lancer );
        player->setLevel( 20 );
        player->setLookAt( Common::CharaLook::Tribe, 1 );
        player->setTerritoryId( pInstance->getGuId() );
        player->setTerritoryTypeId( pInstance->getTerritoryTypeId() );
        player->setPos( { -10.f, 0.f, 0.f }, false );
        player->setIsLogin( false );
        equipAdventurer( *player, {} );
        if( !pInstance->bindPlayer( player->getId() ) )
          return false;
        pInstance->pushActor( player );
        pInstance->setState( InstanceContentState::DutyInProgress );
        pEncounter->onEnterRange( player );
        auto retry = pEncounter->getBNpc( 4126276 );
        retry->addInRangeActor( player );
        player->addInRangeActor( retry );
        retry->aggro( player );
        retry->setHp( retry->getMaxHp() / 2 );
        uint64_t spawned = 0, deadline = 0, hellfire = 0;
        for( unsigned i = 0; i < 550 && player->isAlive(); ++i )
        {
          clock.advance( 100 );
          const auto tick = Common::Util::getTimeMs();
          tasks.update( tick );
          retry->Chara::update( tick );
          pEncounter->update( tick );
          if( auto nail = pEncounter->getBNpc( 4126281 ); nail && !spawned )
          {
            spawned = tick;
            if( !pEncounter->isPriorityTarget( *nail ) || Common::Util::distance( nail->getPos(), Common::Vector3{} ) > 1.f )
              return false;
            retry->takeDamage( retry->getHp(), false );
            if( !retry->isAlive() )
              return false;
          }
          if( !deadline && pInstance->getDirectorVar( 0 ) == 2 )
            deadline = tick;
          if( auto cast = retry->getCurrentAction(); !hellfire && cast && cast->getId() == 458 )
            hellfire = tick;
        }
        Logger::info( "Ifrit failed Nail deadline {} ms, Hellfire start {} ms", deadline - spawned, hellfire - spawned );
        if( !spawned || deadline != spawned + 35000 || hellfire < spawned + 38500 || hellfire > spawned + 39000 ||
            player->isAlive() || pInstance->getState() == InstanceContentState::DutyFinished )
        {
          Logger::error( "Ifrit failed Nail test, player HP={}, director={}", player->getHp(), pInstance->getDirectorVar( 0 ) );
          return false;
        }
        pEncounter->setStatus( EncounterStatus::FAIL );
        pEncounter->update( Common::Util::getTimeMs() );
        auto fresh = pEncounter->getBNpc( 4126276 );
        if( !fresh || fresh == retry || fresh->getHp() != 13884 || pInstance->getDirectorVar( 0 ) ||
            pEncounter->getBNpc( 4126281 ) || !pEncounter->getBNpc( 4126284 ) )
          return false;
        pInstance->removeActor( player );
        Logger::info( "Ifrit lethal Hellfire, no Nail bypass and clean reset passed" );
      }
      mgr.removeTerritoryInstance( pInstance->getGuId() );
    }
    Logger::info( "Sastasha and Ifrit instance bindings, mechanics, deferred actors and resets passed" );
    return true;
  }

  bool testSubActors( Entity::BNpc& parent, Entity::Player& viewer )
  {
    auto pFirst = parent.getSubActor( "First" );
    auto pSecond = parent.getSubActor( "Second" );
    if( !pFirst || !pSecond || pFirst->ordinal != 1 || pSecond->ordinal != 2 )
      return false;

    NpcSpawnPacket main( parent, viewer );
    NpcSpawnPacket first( parent, viewer, pFirst );
    NpcSpawnPacket second( parent, viewer, pSecond );
    if( main.getSourceActor() != parent.getId() || first.getSourceActor() != Common::INVALID_GAME_OBJECT_ID ||
        second.getSourceActor() != Common::INVALID_GAME_OBJECT_ID || first.data().ParentId != parent.getId() ||
        second.data().LayoutId != main.data().LayoutId || first.data().Index == second.data().Index ||
        main.data().Index == first.data().Index || main.data().Index == second.data().Index ||
        !first.data().PermissionInvisibility || !( first.data().Flag & 8 ) )
      return false;

    auto& mgr = Common::Service< Manager::ActionMgr >::ref();
    auto pos = parent.getPos();
    pos.x += 3.f;
    if( !mgr.handleSubActorAction( parent, *pFirst, 733, parent.getId(), pos ) ||
        !mgr.handleSubActorAction( parent, *pSecond, 733, parent.getId(), parent.getPos() ) ||
        !pFirst->pAction || !pSecond->pAction || parent.getCurrentAction() ||
        pFirst->pAction->getResultId() == pSecond->pAction->getResultId() ||
        pFirst->pAction->getPos().x != pos.x || pSecond->pAction->getPos().x != parent.getPos().x )
      return false;
    pFirst->interrupt();
    if( pFirst->pAction || !pSecond->pAction )
      return false;
    parent.cancelSubActors();
    Logger::info( "Subactor packet slots, concurrent casts and independent cancellation passed" );
    return !pSecond->pAction;
  }
}// namespace Sapphire::World::Tests
