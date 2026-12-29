#include "FateSmokeTest.h"
#include "LivingWorld.h"
#include "OfflineRules.h"

#include <filesystem>
#include <fstream>

#include <Actor/EventObject.h>
#include <Navi/NaviProvider.h>
#include <AI/Controller/Controller.h>
#include <Actor/Player.h>
#include <Event/EventDefs.h>
#include <Manager/EventMgr.h>
#include <Manager/FateMgr.h>
#include <Manager/TerritoryMgr.h>
#include <Service.h>
#include <Network/CommonActorControl.h>
#include <Network/PacketWrappers/FateContextWorkPacket.h>
#include <Network/PacketWrappers/NpcSpawnPacket.h>
#include <Util/Util.h>

using namespace Sapphire;
using namespace Sapphire::Network::ActorControl;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

namespace Sapphire::World::Manager
{
  static bool testFateDefinition( const std::string& path, Encounter::EncounterDefinition& variant )
  {
    std::ifstream input( "data/encounterTimelines/" + path + ".json" );
    auto data = nlohmann::json::parse( input );
    auto rejected = [ & ] {
      try
      {
        Encounter::EncounterDefinition::parse( data, path );
      } catch( const std::invalid_argument& )
      {
        return true;
      }
      return false;
    };

    // Change the objective without changing the actor templates or their layouts.
    auto& actor = data.at( "actors" ).at( 0 );
    actor.erase( "onDefeat" );
    if( !rejected() )
      return false;
    auto& steps = actor[ "onDefeat" ];
    steps.push_back( { { "type", "grantFateItem" }, { "data", { { "amount", 1 } } } } );
    if( !rejected() )
      return false;
    steps[ 0 ][ "type" ] = "advanceFate";
    steps.push_back( { { "type", "failFate" } } );
    if( !rejected() )
      return false;
    steps.erase( 1 );
    data.at( "completion" ).erase( "trackHpLayout" );
    data[ "completion" ][ "count" ] = 4;
    steps[ 0 ][ "data" ][ "amount" ] = 2;
    data[ "actors" ][ 1 ][ "onDefeat" ] = steps;
    actor.erase( "onDefeat" );
    variant = Encounter::EncounterDefinition::parse( data, path );
    return true;
  }

  bool FateSmokeTest::run( Sapphire::Territory& territory )
  {
    auto pMgr = territory.getFateMgr();
    auto definitionCount = []( const std::string& zone )
    {
      size_t count = 0;
      for( const auto& file : std::filesystem::directory_iterator( "data/encounterTimelines/fates/" + zone ) )
        if( file.path().extension() == ".json" )
          ++count;
      return count;
    };
    const auto expected = definitionCount( territory.getInternalName() );
    Encounter::EncounterDefinition variant;
    if( !pMgr || pMgr->m_fates.size() != expected || !territory.getPlayers().empty() ||
        !pMgr->m_fates.count( 604 ) || !testFateDefinition( pMgr->m_fates.at( 604 ).definition.timeline, variant ) )
    {
      Logger::error( "Central Shroud FATE definition validation failed" );
      return false;
    }

    // The test player has no main hand, so calculateStats skips HP and MP.
    struct TestPlayer : Entity::Player {
      TestPlayer()
      {
        m_hp = m_maxHp = 100;
        m_mp = m_maxMp = 100;
        m_tp = 1000;
      }
    };
    auto pPlayer = std::make_shared< TestPlayer >();
    pPlayer->setId( 0x10000123 );
    pPlayer->setTerritoryId( territory.getGuId() );
    const auto now = Common::Util::getTimeMs();
    const auto baseline = territory.getBNpcs().size();
    struct ExpectedBaseExp
    {
      uint32_t id;
      uint32_t exp;
      bool seen = false;
    };
    ExpectedBaseExp expectedBaseExp[] = {
      { 225, 450 }, { 191, 1137 }, { 194, 4550 }, { 501, 3290 },
      { 503, 9400 }, { 639, 6960 }, { 646, 13920 }, { 647, 17400 }
    };

    for( uint16_t area : { 134, 135, 137, 138, 139, 140, 141, 145, 146, 147, 152, 153, 154, 155, 156, 180 } )
    {
      auto pZone = Common::Service< TerritoryMgr >::ref().getTerritoryByTypeId( area );
      auto pRotation = pZone ? pZone->getFateMgr() : nullptr;
      if( !pRotation || pRotation->m_fates.empty() || pRotation->m_fates.size() != definitionCount( pZone->getInternalName() ) )
        return false;
      pPlayer->setTerritoryId( pZone->getGuId() );
      const auto count = pZone->getBNpcs().size();
      for( auto& [ id, fate ] : pRotation->m_fates )
      {
        Logger::info( "Testing regional FATE {} in {}", id, area );
        for( auto& expected : expectedBaseExp )
          if( expected.id == id )
          {
            expected.seen = true;
            if( fate.config().exp != expected.exp )
            {
              Logger::error( "Regional FATE {} in {} base EXP mismatch: expected {}, got {}",
                             id, area, expected.exp, fate.config().exp );
              return false;
            }
          }
        pRotation->activate( fate, now );
        if( !fate.pEncounter )
          return false;
        Entity::BNpcPtr defender;
        for( const auto& actor : fate.definition.participants )
          if( actor.onDefeat.type == Encounter::FateDefeat::Type::Fail )
          {
            defender = fate.pEncounter->getBNpc( actor.layoutId );
            if( !defender || !defender->isAlive() || ( actor.level && defender->getLevel() != actor.level ) )
              return false;
            pPlayer->setPos( defender->getPos(), false );
            if( !fate.inRange( *pPlayer ) )
              return false;
          }
        if( fate.config().escortPathId )
        {
          if( !defender || fate.status != Common::FateStatus::Preparing )
            return false;
          pRotation->start( fate, now );
        }
        if( auto collection = fate.config().collection )
        {
          auto collector = fate.pEncounter->getBNpc( fate.config().startLayout );
          if( !collector || !collector->getLevel() || fate.status != Common::FateStatus::Preparing )
            return false;
          auto gatherer = std::make_shared< TestPlayer >();
          gatherer->setId( 0x10000124 );
          gatherer->setTerritoryId( pZone->getGuId() );
          gatherer->setTerritoryTypeId( area );
          gatherer->initInventory();
          gatherer->setClassJob( Common::ClassJob::Gladiator );
          gatherer->setLevel( 1 );
          gatherer->setLoadingComplete( true );
          gatherer->setPos( collector->getPos(), false );
          pRotation->updatePlayer( fate, *gatherer );
          pRotation->handleCommand( *gatherer, PacketCommand::FATE_INIT_RETURN, id, 0 );
          pRotation->start( fate, now );
          if( fate.objects.size() != collection->positions.size() || fate.objects.empty() ||
              gatherer->getFateId() != id )
            return false;
          auto node = fate.objects.begin();
          for( uint32_t n = 0; n < fate.config().goal; ++n )
          {
            gatherer->setPos( node->second->getPos(), false );
            const auto time = now + n * collection->reuseSeconds * 1000ULL;
            fate.collect( *gatherer, node->first, time );
            if( collection->reuseSeconds )
            {
              fate.collect( *gatherer, node->first, time + collection->reuseSeconds * 1000ULL - 1 );
              if( fate.participants.at( gatherer->getId() ).itemCount != n + 1 )
                return false;
            }
            if( ++node == fate.objects.end() )
              node = fate.objects.begin();
          }
          gatherer->setPos( collector->getPos(), false );
          if( !fate.deliver( *gatherer, collector->getId(), collection->item, fate.config().goal, now ) )
            return false;
          pRotation->clearPlayer( *gatherer );
        }
        else if( auto layout = fate.config().trackHpLayout )
        {
          auto pBoss = fate.pEncounter->getBNpc( layout );
          if( !pBoss || pBoss->getFateId() != id || !pBoss->isAlive() )
            return false;
          if( defender && !pBoss->hateListHasActor( defender ) )
            return false;
          pPlayer->setPos( pBoss->getPos(), false );
          if( !fate.inRange( *pPlayer ) )
            return false;
          pRotation->onDeath( *pBoss );
        }
        else
        {
          // Exercise both fixed groups and replenishing waves. Remove each
          // defeated actor before ticking the director to free its spawn slot.
          for( uint32_t wave = 0; wave < fate.config().goal && fate.progress < 100; ++wave )
          {
            std::vector< Entity::BNpcPtr > enemies;
            for( const auto& [ entityId, npc ] : pZone->getBNpcs() )
              if( npc->getFateId() == id && npc->getBNpcType() == Common::BNpcType::Enemy )
                enemies.push_back( npc );
            if( enemies.empty() )
              return false;
            if( id == 349 )
            {
              auto ally = fate.pEncounter->getBNpc( 4103559 );
              auto nav = pZone->getNaviProvider();
              if( !ally || !ally->isAlive() || ally->getBNpcType() != Common::BNpcType::Friendly ||
                  fate.config().goal != 9 || enemies.size() != 3 || !nav )
                return false;
              for( const auto& npc : enemies )
              {
                if( !npc->hateListHasActor( ally ) || !ally->hateListHasActor( npc ) ||
                    !nav->isAgentNavigable( npc->getAgentId() ) ||
                    !nav->isPointReachable( npc->getPos(), ally->getPos() ) )
                {
                  Logger::error( "Copied Peistes wave {} cannot engage the Brass Blade at {}, {}, {}",
                                 wave, npc->getPos().x, npc->getPos().y, npc->getPos().z );
                  return false;
                }
              }
              if( !wave )
              {
                // Step the actual combat controller and the zone crowd before simulating kills.
                for( uint64_t elapsed = 100; elapsed <= 2000; elapsed += 100 )
                {
                  nav->update( 0.1f );
                  for( const auto& npc : enemies )
                    npc->update( now + elapsed );
                }
                for( const auto& npc : enemies )
                  if( Common::Util::distance( npc->getPos(), npc->getSpawnPos() ) < 1.f )
                  {
                    Logger::error( "Copied Peistes enemy {} never left its spawn", npc->getId() );
                    return false;
                  }
              }
              if( wave == 2 )
              {
                const auto before = fate.progress;
                pRotation->onDeath( *ally );
                if( fate.progress != before || fate.completed != 6 || fate.failed )
                  return false;
              }
              Logger::info( "Copied Peistes wave {} has three reachable enemies fighting the Brass Blade", wave );
            }
            for( const auto& npc : enemies )
            {
              if( defender && !npc->hateListHasActor( defender ) )
                return false;
              pPlayer->setPos( npc->getPos(), false );
              if( !npc->isAlive() || !fate.inRange( *pPlayer ) )
                return false;
              pRotation->onDeath( *npc );
              pZone->removeActor( npc );
              if( fate.config().escortPathId && fate.completed == 1 )
              {
                fate.updateObjective( now + 250 );
                auto controller = defender->getController();
                if( !controller || !controller->getPath().m_active || fate.failed ||
                    controller->getPath().m_serverPathId != fate.config().escortPathId ||
                    controller->getPath().m_points.empty() )
                {
                  Logger::error( "Escort {} did not start moving after the first kill", id );
                  return false;
                }
              }
            }
            if( fate.config().escortPathId )
            {
              if( fate.completed != fate.config().goal - 1 || fate.progress == 100 )
                return false;
              fate.updateObjective( now + 1000 );
              if( fate.progress == 100 || fate.failed )
                return false;
              // Tick the controller without moving the zone's navigation crowd.
              // This also exercises direct movement on maps without a mesh.
              auto controller = defender->getController();
              for( uint64_t elapsed = 1100; elapsed <= 110000 && fate.progress != 100; elapsed += 100 )
              {
                const auto before = controller->getPath().m_currPointIndex;
                controller->update( now + elapsed );
                if( controller->getPath().m_currPointIndex > before + 1 )
                  return false;
                fate.updateObjective( now + elapsed );
                if( fate.failed || ( elapsed == 1100 && fate.progress == 100 ) )
                  return false;
              }
              const auto& path = controller->getPath();
              if( fate.progress != 100 || path.m_active || path.m_points.empty() ||
                  path.m_currPointIndex != path.m_points.size() ||
                  Common::Util::distance( defender->getPos(), path.m_points.back() ) > 4.f )
              {
                Logger::error( "Escort {} failed to reach its destination", id );
                return false;
              }
              Logger::info( "Escort {} reached server path {} point {}", id, path.m_serverPathId, path.m_currPointIndex );
            }
            else if( fate.progress < 100 )
              fate.pEncounter->update( now + ( wave + 1 ) * 30000 );
          }
        }
        if( fate.progress != 100 || fate.failed )
          return false;
        pRotation->remove( fate );
        if( defender )
        {
          pRotation->activate( fate, now );
          auto guard = fate.pEncounter->getBNpc( defender->getLayoutId() );
          if( !guard || !guard->isAlive() )
            return false;
          pRotation->onDeath( *guard );
          if( !fate.failed || fate.progress )
            return false;
          pRotation->remove( fate );
        }
        if( pZone->getBNpcs().size() != count )
          return false;
      }
    }
    for( const auto& expected : expectedBaseExp )
      if( !expected.seen )
      {
        Logger::error( "Regional base EXP check did not encounter FATE {}", expected.id );
        return false;
      }
    pPlayer->setTerritoryId( territory.getGuId() );
    // With the same FATE ID and layouts, the edited timeline makes the first add
    // worth two points and the original boss worth none.
    auto& changed = pMgr->m_fates.at( variant.fate.id );
    std::swap( changed.definition, variant );
    pMgr->activate( changed, now );
    auto pOriginal = changed.pEncounter->getBNpc( 4309354 );
    auto pScoringAdd = changed.pEncounter->getBNpc( 4302225 );
    if( !pOriginal || !pScoringAdd )
      return false;
    pMgr->onDeath( *pOriginal );
    if( changed.completed )
      return false;
    pMgr->onDeath( *pScoringAdd );
    if( changed.completed != 2 || changed.progress != 50 )
      return false;
    pMgr->remove( changed );
    std::swap( changed.definition, variant );
    Logger::info( "FATE objective reassignment and weighted progress passed" );

    for( auto& [ id, fate ] : pMgr->m_fates )
    {
      Logger::debug( "Testing FATE {} ({})", id, fate.definition.name );
      pMgr->activate( fate, now );
      auto actors = [ & ] {
        std::vector< Entity::BNpcPtr > result;
        for( const auto& [ entityId, pNpc ] : territory.getBNpcs() )
          if( pNpc->getFateId() == id )
            result.push_back( pNpc );
        return result;
      };
      if( fate.config().startLayout )
      {
        if( fate.status != Common::FateStatus::Preparing || fate.startEpoch || actors().size() != 1 ||
            !fate.pEncounter->getBNpc( fate.config().startLayout ) )
          return false;
        pMgr->start( fate, now + 100 );
        if( fate.status != Common::FateStatus::Active || fate.started != now + 100 )
          return false;
      }
      auto spawned = actors();
      if( spawned.empty() || pMgr->eligible( fate, now ) )
        return false;
      for( auto& pNpc : spawned )
      {
        pPlayer->setPos( pNpc->getPos(), false );
        if( ( pNpc->getBNpcType() != Common::BNpcType::Friendly && !fate.inRange( *pPlayer ) ) ||
            pPlayer->canInteractWithFate( *pNpc ) )
          return false;
        pPlayer->setFateId( id );
        if( !pNpc->canInteractWithFate( *pPlayer ) )
          return false;
        pPlayer->setFateId( 0 );
      }
      if( id == 136 )
      {
        auto pGuard = fate.pEncounter->getBNpc( 3895606 );
        auto pBoss = fate.pEncounter->getBNpc( fate.config().trackHpLayout );
        if( !pGuard || !pBoss || !pBoss->hateListHasActor( pGuard ) )
          return false;
        pMgr->onDeath( *pGuard );
        if( !fate.failed || fate.progress )
          return false;
        pMgr->finish( fate, now + 1, false );
        pMgr->remove( fate );
        pMgr->activate( fate, now + 2 );
        pMgr->start( fate, now + 3 );
      }
      if( fate.config().collection )
      {
        if( fate.objects.size() != fate.config().collection->positions.size() )
          return false;
        pMgr->finish( fate, now + 300000, false );
        pMgr->remove( fate );
        if( !fate.objects.empty() || territory.getBNpcs().size() != baseline )
          return false;
        fate.nextStart = 0;
        continue;
      }
      if( id == 142 )
      {
        const uint32_t bases[] = { 488, 601, 602 };
        const uint32_t counts[] = { 1, 3, 9 };
        const uint32_t hp[] = { 1476, 738, 181 };
        for( uint32_t generation = 0; generation < 3; ++generation )
        {
          const auto wave = actors();
          if( wave.size() != counts[ generation ] )
            return false;
          for( const auto& pNpc : wave )
          {
            if( pNpc->getBNpcBaseId() != bases[ generation ] || pNpc->getMaxHp() != hp[ generation ] ||
                ( generation && pNpc->getLayoutId() != 3852622 ) )
              return false;
            pMgr->onDeath( *pNpc );
            territory.removeActor( pNpc );
            if( fate.progress != fate.completed * 100 / 13 )
              return false;
          }
        }
        if( !actors().empty() || fate.completed != 13 )
          return false;
        Logger::info( "Lou Carcolh split waves and 13-step progress passed" );
      }
      else if( id == 604 )
      {
        for( auto layout : { 4302225u, 4302226u } )
        {
          auto pAdd = fate.pEncounter->getBNpc( layout );
          if( !pAdd )
            return false;
          pMgr->onDeath( *pAdd );
          if( fate.failed || fate.completed || fate.progress )
            return false;
        }
        Logger::info( "FATE objective validation and supporting actor exclusions passed" );
      }
      else if( !fate.config().trackHpLayout )
      {
        fate.pEncounter->update( now + 30000 );
        const auto cap = actors().size();
        fate.pEncounter->update( now + 60000 );
        if( actors().size() != cap || cap < 2 )
          return false;
        auto enemy = std::find_if( spawned.begin(), spawned.end(), []( const auto& pNpc ) {
          return pNpc->getBNpcType() == Common::BNpcType::Enemy;
        } );
        if( enemy == spawned.end() )
          return false;
        pMgr->onDeath( **enemy );
        territory.removeActor( *enemy );
        fate.pEncounter->update( now + 90000 );
        if( !fate.progress || actors().size() != cap )
          return false;
      }

      for( uint32_t wave = 0; wave < fate.config().goal && fate.completed < fate.config().goal; ++wave )
      {
        for( auto& pNpc : actors() )
        {
          if( pNpc->getBNpcType() == Common::BNpcType::Friendly )
            continue;
          pMgr->onDeath( *pNpc );
          if( !fate.config().trackHpLayout )
            territory.removeActor( pNpc );
        }
        fate.pEncounter->update( now + 120000 + wave * 30000 );
      }
      if( fate.progress != 100 || fate.completed != fate.config().goal || fate.failed )
        return false;
      pMgr->finish( fate, now + 300000, true );
      pMgr->remove( fate );
      if( pMgr->eligible( fate, now + 300001 ) || pMgr->eligible( fate, fate.nextStart ) != fate.config().enabled ||
          territory.getBNpcs().size() != baseline )
        return false;
      fate.nextStart = 0;
    }
    Logger::info( "Central Shroud FATE timeline smoke tests passed" );

    // Force a roll in Central Shroud and verify another territory observes it.
    auto east = Common::Service< TerritoryMgr >::ref().getTerritoryByTypeId( 152 )->getFateMgr();
    auto& easternSite = east->m_fates.at( 198 );
    auto& centralSite = pMgr->m_fates.at( 196 );
    for( auto& [ id, fate ] : pMgr->m_fates )
      fate.nextStart = id == 196 ? 0 : now + 1;
    pMgr->m_nextRoll = 0;
    pMgr->roll( now, 0 );
    if( !centralSite.pEncounter )
      return false;
    auto odin = centralSite.pEncounter->getBNpc( centralSite.config().trackHpLayout );
    const auto expiresAt = now + centralSite.config().cooldown * 1000ULL;
    if( !odin || odin->getBNpcNameId() != 887 || odin->getLevel() != 50 ||
        east->eligible( easternSite, expiresAt - 1 ) || !east->eligible( easternSite, expiresAt ) )
      return false;
    pMgr->remove( centralSite );
    for( auto& [ id, fate ] : pMgr->m_fates )
      fate.nextStart = 0;
    pMgr->m_nextRoll = 0;
    Logger::info( "Steel Reign shared rotation cooldown passed" );

    // Simulate the client handshake and one kill without writing currency to a character database.
    auto& boss = pMgr->m_fates.at( 123 );
    const auto gil = boss.definition.fate.gil;
    const auto seals = boss.definition.fate.seals;
    boss.definition.fate.gil = 0;
    boss.definition.fate.seals = 0;
    pPlayer->setTerritoryTypeId( territory.getTerritoryTypeId() );
    pPlayer->initInventory();
    pPlayer->setClassJob( Common::ClassJob::Gladiator );
    pPlayer->setLevel( 20 );
    pPlayer->setLookAt( Common::CharaLook::Tribe, 1 );
    pPlayer->setCurrentExp( 0 );
    pPlayer->setLoadingComplete( true );
    pPlayer->setPos( boss.definition.position, false );
    territory.pushActor( pPlayer );
    pMgr->m_nextRoll = now + 600000;
    pMgr->activate( boss, now );
    pMgr->update( now );
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_LEVEL_SYNC, 123, 1 );
    if( pPlayer->getFateId() || pPlayer->getLevelSync() )
      return false;
    // A passing adventurer can join while the observer has yet to acknowledge the FATE.
    auto sprite = boss.pEncounter->getBNpc( boss.config().trackHpLayout );
    pPlayer->setConnected( true );
    pPlayer->addInRangeActor( sprite );
    VisitorRules visitors{ 0, 1, false };
    LivingWorld::simulate( *pPlayer, 1000, visitors );
    auto passer = LivingWorld::visitor( *pPlayer, 0 );
    if( !passer )
      return false;
    // Place the encounter alongside the generated route so roster and navmesh
    // randomness cannot determine whether the traveller is inside the event.
    const auto center = boss.definition.position;
    const auto spawn = sprite->getPos();
    boss.definition.position = passer->getPos();
    sprite->setPos( passer->getPos(), false );
    passer->setLevel( 20 );
    passer->calculateStats();
    passer->resetHp();
    LivingWorld::simulate( *pPlayer, 4000, visitors );
    if( passer->getFateId() != 123 || passer->getEffectiveLevel() != boss.config().syncLevel ||
        !passer->canResolveAction( *sprite ) || pPlayer->getFateId() || boss.participants.count( passer->getId() ) )
      return false;
    // Damage taken during the fight survives unsync. Set HP after the initial regeneration tick.
    passer->setHp( passer->getMaxHp() * 3 / 4 );
    // Even queued actions must stop when the event ends.
    boss.status = Common::FateStatus::Completed;
    if( passer->canResolveAction( *sprite ) )
      return false;
    LivingWorld::simulate( *pPlayer, 4100, visitors );
    boss.status = Common::FateStatus::Active;
    if( passer->getFateId() || passer->getLevelSync() || sprite->hateListHasActor( passer ) || passer->canResolveAction( *sprite ) ||
        passer->getHp() * 100 < passer->getMaxHp() * 74 || passer->getHp() * 100 > passer->getMaxHp() * 76 )
    {
      Logger::error( "Visitor FATE cleanup failed, FATE {}, cap {}, enmity {}, HP {}/{}", passer->getFateId(),
                     passer->getLevelSync(), sprite->hateListHasActor( passer ), passer->getHp(), passer->getMaxHp() );
      return false;
    }
    LivingWorld::logout( *pPlayer );
    boss.definition.position = center;
    sprite->setPos( spawn, false );
    pPlayer->setConnected( false );
    Logger::info( "Independent visitor FATE participation, temporary level sync and cleanup passed" );

    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_INIT_RETURN, 123, 0 );
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_LEVEL_SYNC, 123, 1 );
    if( pPlayer->getFateId() != 123 || pPlayer->getEffectiveLevel() != boss.config().syncLevel )
      return false;
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_LEVEL_SYNC, 123, 0 );
    if( pPlayer->getFateId() || pPlayer->getLevelSync() )
      return false;
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_LEVEL_SYNC, 123, 1 );
    auto pBoss = boss.pEncounter->getBNpc( boss.config().trackHpLayout );
    pBoss->hateListAdd( pPlayer, 1 );
    pBoss->setHp( ( pBoss->getMaxHp() + 1 ) / 2 );
    pMgr->update( now + 500 );
    if( boss.progress != 50 )
      return false;
    pMgr->onDeath( *pBoss );
    pMgr->update( now + 1000 );
    pMgr->update( now + 1500 );
    // The launcher test fixture gives half EXP for FATEs, independent of kill and quest rates.
    if( pPlayer->getFateId() || pPlayer->getLevelSync() || pPlayer->getCurrentExp() != boss.config().exp / 2 )
      return false;
    pMgr->update( now + 7000 );
    boss.definition.fate.gil = gil;
    boss.definition.fate.seals = seals;
    if( boss.pEncounter || !boss.participants.empty() )
      return false;
    Logger::info( "FATE registration, sync, boss progress and single EXP payout passed" );

    auto& training = pMgr->m_fates.at( 136 );
    pMgr->activate( training, now + 7100 );
    auto pRecruit = training.pEncounter->getBNpc( training.config().startLayout );
    pPlayer->setPos( pRecruit->getPos(), false );
    pPlayer->resetHp();
    pMgr->updatePlayer( training, *pPlayer );
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_INIT_RETURN, 136, 0 );
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_START, 136, 0 );
    if( training.status != Common::FateStatus::Preparing )
    {
      Logger::error( "Training Day started without a valid recruit ID" );
      return false;
    }
    pMgr->start( training, training.started + training.config().duration * 1000ULL );
    if( training.status != Common::FateStatus::Preparing )
      return false;
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_START, 136, pRecruit->getId() );
    if( training.status != Common::FateStatus::Active || !training.pEncounter->getBNpc( training.config().trackHpLayout ) )
    {
      Logger::error( "Training Day failed to start, state {}, initialized {}, player HP {}, recruit HP {}, distance {}",
                     static_cast< uint8_t >( training.status ), training.isInitialized( pPlayer->getId() ),
                     pPlayer->getHp(), pRecruit->getHp(), Common::Util::distance( pPlayer->getPos(), pRecruit->getPos() ) );
      return false;
    }
    pMgr->finish( training, now + 7200, false );
    pMgr->remove( training );
    training.nextStart = 0;
    Logger::info( "FATE recruit interaction and boss activation passed" );

    auto& eventMgr = Common::Service< EventMgr >::ref();
    for( uint16_t id : { 601, 603 } )
    {
      auto& fate = pMgr->m_fates.at( id );
      if( !fate.config().collection )
      {
        Logger::error( "Collection FATE {} smoke test failed at line {}", id, __LINE__ );
        return false;
      }
      const auto itemId = fate.config().collection->item;
      if( fate.stackMax != 99 )
      {
        Logger::error( "Unexpected 3.3 EventItem stack limit {} for item {}", fate.stackMax, itemId );
        return false;
      }
      pMgr->activate( fate, now );
      auto pNpc = fate.pEncounter->getBNpc( fate.config().startLayout );
      pPlayer->setPos( pNpc->getPos(), false );
      pMgr->updatePlayer( fate, *pPlayer );
      pMgr->handleCommand( *pPlayer, PacketCommand::FATE_INIT_RETURN, id, 0 );
      auto talk = [ & ]( uint32_t actorId, uint16_t scene ) {
        eventMgr.eventStart( *pPlayer, actorId, Common::FATE_DIRECTOR_ID, Event::EventHandler::Talk, 0, 0 );
        pMgr->onTalk( *pPlayer, actorId );
        auto pEvent = pPlayer->getEvent( Common::FATE_DIRECTOR_ID );
        return pEvent && pEvent->hasPlayedScene() && pEvent->getScenePlayParams()->getParams( scene );
      };
      auto close = [ & ]( uint16_t scene ) {
        eventMgr.handleReturnEventScene( *pPlayer, Common::FATE_DIRECTOR_ID, scene, 0, 0, {} );
      };
      pMgr->interact( *pPlayer );
      auto pIntro = pPlayer->getEvent( Common::FATE_DIRECTOR_ID );
      if( !pIntro || !pIntro->getScenePlayParams()->getParams( 3 ) )
      {
        Logger::error( "Collection FATE {} smoke test failed at line {}", id, __LINE__ );
        return false;
      }
      pMgr->handleCommand( *pPlayer, PacketCommand::FATE_START, id, pNpc->getId() );
      close( 3 );
      if( fate.objects.size() != ( id == 601 ? 6 : 8 ) || !talk( pNpc->getId(), 1 ) )
      {
        Logger::error( "Collection FATE {} smoke test failed at line {}", id, __LINE__ );
        return false;
      }
      close( 1 );

      const auto pNode = fate.objects.begin()->second;
      pPlayer->setPos( pNode->getPos(), false );
      if( !talk( pNode->getId(), 4 ) )
      {
        Logger::error( "Collection FATE {} smoke test failed at line {}", id, __LINE__ );
        return false;
      }
      close( 4 );
      pMgr->onCollect( *pPlayer, pNode->getId() );
      auto& participant = fate.participants.at( pPlayer->getId() );
      if( participant.itemCount != 1 || fate.progress )
      {
        Logger::error( "Collection FATE {} smoke test failed at line {}", id, __LINE__ );
        return false;
      }
      for( const auto& [ entityId, pEnemy ] : territory.getBNpcs() )
      {
        if( pEnemy->getFateId() == id && pEnemy->getBNpcType() == Common::BNpcType::Enemy )
        {
          pEnemy->hateListAdd( pPlayer, 1 );
          pMgr->onDeath( *pEnemy );
          break;
        }
      }
      if( participant.itemCount != 2 || fate.progress || participant.credit )
      {
        Logger::error( "Collection {} after kill, inventory {}/{}, progress {}, credit {}", id, participant.itemCount, fate.stackMax, fate.progress, participant.credit );
        return false;
      }

      pPlayer->setPos( pNpc->getPos(), false );
      if( !talk( pNpc->getId(), 2 ) )
        return false;
      // A stale request cannot debit a different run, even if the player rejoins before a retry.
      pPlayer->setFateId( 0 );
      eventMgr.handleYieldEventScene( *pPlayer, Common::FATE_DIRECTOR_ID, 2, 0, 2, { itemId, 1 } );
      pPlayer->setFateId( id );
      eventMgr.handleYieldEventScene( *pPlayer, Common::FATE_DIRECTOR_ID, 2, 0, 2, { itemId, 1 } );
      close( 2 );
      if( fate.deliver( *pPlayer, pNode->getId(), itemId, 1, now ) )
        return false;
      if( participant.itemCount != 2 || fate.progress || !talk( pNpc->getId(), 2 ) )
        return false;
      pPlayer->setPos( pNode->getPos(), false );
      eventMgr.handleYieldEventScene( *pPlayer, Common::FATE_DIRECTOR_ID, 2, 0, 2, { itemId, 1 } );
      close( 2 );
      if( participant.itemCount != 2 || fate.progress )
        return false;
      pPlayer->setPos( pNpc->getPos(), false );
      auto handIn = [ & ]( uint32_t item, uint32_t quantity ) {
        if( !talk( pNpc->getId(), 2 ) )
          return false;
        eventMgr.handleYieldEventScene( *pPlayer, Common::FATE_DIRECTOR_ID, 2, 0, 2, { item, quantity } );
        eventMgr.handleYieldEventScene( *pPlayer, Common::FATE_DIRECTOR_ID, 2, 0, 2, { item, quantity } );
        close( 2 );
        return true;
      };
      if( !handIn( itemId + 1, 1 ) || !handIn( itemId, 3 ) || !handIn( itemId, 1 ) ||
          participant.itemCount != 1 || fate.completed != 1 || fate.progress != 100 / fate.config().goal )
      {
        Logger::error( "Collection FATE {} smoke test failed at line {}", id, __LINE__ );
        return false;
      }

      for( uint32_t i = 0; i < fate.config().goal; ++i )
      {
        const auto pObject = std::next( fate.objects.begin(), ( i + 1 ) % fate.objects.size() )->second;
        pPlayer->setPos( pObject->getPos(), false );
        pMgr->onCollect( *pPlayer, pObject->getId() );
      }
      pPlayer->setPos( pNpc->getPos(), false );
      if( !handIn( itemId, fate.config().goal - 1 ) || fate.progress != 100 || !fate.deliveryDeadline || participant.itemCount != 2 ||
          !handIn( itemId, 1 ) || participant.itemCount != 1 || participant.credit != fate.config().goal + 1 )
      {
        Logger::error( "Collection FATE {} smoke test failed at line {}", id, __LINE__ );
        return false;
      }

      const auto deadline = fate.deliveryDeadline;
      if( fate.deliver( *pPlayer, pNpc->getId(), itemId, 1, deadline ) || participant.itemCount != 1 ||
          participant.credit != fate.config().goal + 1 )
        return false;
      const auto oldExp = pPlayer->getCurrentExp();
      const auto oldGil = fate.definition.fate.gil;
      const auto oldSeals = fate.definition.fate.seals;
      fate.definition.fate.gil = 0;
      fate.definition.fate.seals = 0;
      pMgr->m_nextUpdate = 0;
      pMgr->update( deadline - 500 );
      if( fate.finished || pPlayer->getCurrentExp() != oldExp )
      {
        Logger::error( "Collection FATE {} smoke test failed at line {}", id, __LINE__ );
        return false;
      }
      pMgr->update( deadline );
      pMgr->update( deadline + 500 );
      if( !fate.finished || pPlayer->getCurrentExp() != oldExp + fate.config().exp / 2 || fate.pEncounter ||
          !fate.participants.empty() || !fate.objects.empty() || territory.getEObj( pNode->getId() ) )
      {
        Logger::error( "Collection FATE {} smoke test failed at line {}", id, __LINE__ );
        return false;
      }
      fate.definition.fate.gil = oldGil;
      fate.definition.fate.seals = oldSeals;
      fate.nextStart = 0;
      pMgr->m_nextUpdate = 0;
      Logger::info( "FATE {} collection, NPC hand-ins, grace period, payout and cleanup passed", id );
    }

    // A Mother Scorned reuses two layouts across eight distinct kills.
    auto& hogs = pMgr->m_fates.at( 127 );
    pPlayer->setLevel( hogs.config().level );
    pPlayer->setPos( hogs.definition.position, false );
    pMgr->activate( hogs, now );
    pMgr->updatePlayer( hogs, *pPlayer );
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_INIT_RETURN, 127, 0 );
    if( pPlayer->getFateId() != 127 )
      return false;

    uint32_t kills = 0;
    for( uint8_t expected : { 12, 25, 37, 50, 62, 75, 87, 100 } )
    {
      hogs.pEncounter->update( now + kills * 12000 );
      const auto& enemies = territory.getBNpcs();
      auto it = std::find_if( enemies.begin(), enemies.end(), []( const auto& pair ) {
        return pair.second->getFateId() == 127 && pair.second->getBNpcNameId() == 542;
      } );
      if( it == enemies.end() )
        return false;
      auto pHog = it->second;
      pHog->hateListAdd( pPlayer, 1 );
      pMgr->onDeath( *pHog );
      // A repeated death notification must not fire a second outcome for this spawn.
      pMgr->onDeath( *pHog );
      pHog->hateListClear();
      territory.removeActor( pHog );
      ++kills;
      if( kills == 4 )
        pMgr->handleCommand( *pPlayer, PacketCommand::FATE_SYNC_CONTEXT_WORK, 127, 0 );
      FateContextWorkPacket progressPacket( pPlayer->getId(), hogs.config().id, hogs.progress );
      if( progressPacket.data().fateId != 127 || progressPacket.data().progress != expected ||
          hogs.completed != kills || hogs.participants.at( pPlayer->getId() ).credit != kills )
      {
        Logger::error( "A Mother Scorned kill {} expected {}%, got {}% with {} credit", kills, expected,
                       progressPacket.data().progress, hogs.participants.at( pPlayer->getId() ).credit );
        return false;
      }
    }
    const auto hogGil = hogs.definition.fate.gil;
    const auto hogSeals = hogs.definition.fate.seals;
    hogs.definition.fate.gil = 0;
    hogs.definition.fate.seals = 0;
    pPlayer->setCurrentExp( 0 );
    pMgr->update( now + 96000 );
    if( hogs.status != Common::FateStatus::Completed || pPlayer->getCurrentExp() != hogs.config().exp / 2 || pPlayer->getFateId() )
      return false;
    hogs.definition.fate.gil = hogGil;
    hogs.definition.fate.seals = hogSeals;
    pMgr->remove( hogs );
    hogs.nextStart = 0;
    pMgr->m_nextUpdate = 0;
    Logger::info( "A Mother Scorned progress packets, context resync and completion passed" );

    // Override the live rotation to check that the cap and draw interval come from the zone.
    const auto rotation = pMgr->m_rotation;
    pMgr->m_rotation.maxActive = 1;
    pMgr->m_rotation.intervalMs = 500;
    pMgr->m_nextRoll = 0;
    pMgr->update( now + 8000 );
    if( pMgr->m_nextRoll != now + 8500 )
      return false;
    pMgr->update( now + 8500 );
    size_t count = 0;
    for( auto& [ id, fate ] : pMgr->m_fates )
    {
      if( !fate.pEncounter )
        continue;
      ++count;
      pMgr->remove( fate );
    }
    if( count != 1 )
      return false;
    pMgr->m_rotation = rotation;
    Logger::info( "FATE rotation settings and active limit passed" );

    // Advance the actual scheduler through a full rotation, timeout and last-player exit.
    pMgr->m_nextRoll = 0;
    for( uint32_t step = 0; step < 4; ++step )
      pMgr->update( now + 10000 + step * 20000 );
    std::vector< Fate* > active;
    for( auto& [ id, fate ] : pMgr->m_fates )
    {
      if( !fate.pEncounter )
        continue;
      const auto& center = fate.definition.position;
      for( const auto* pOther : active )
      {
        const auto& other = pOther->definition.position;
        if( std::hypot( center.x - other.x, center.z - other.z ) <= fate.definition.position2.x + pOther->definition.position2.x )
          return false;
      }
      active.push_back( &fate );
    }
    if( active.size() != 4 )
      return false;
    auto& first = *active.front();
    pPlayer->setLevel( 1 );
    pPlayer->setPos( first.definition.position, false );
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_SYNC_CONTEXT_WORK, first.config().id, 0 );
    if( pPlayer->getFateId() != first.config().id )
      return false;
    pPlayer->setPos( first.definition.position.x, first.definition.position.y + first.definition.position2.y + 1.f,
                     first.definition.position.z, false );
    pMgr->update( now + 80000 );
    if( pPlayer->getFateId() )
      return false;
    pMgr->m_nextRoll = now + 1100000;
    pMgr->update( now + 1000000 );
    for( const auto* pFate : active )
      if( !pFate->finished || pFate->status != Common::FateStatus::Inactive || pFate->pEncounter ||
          !pFate->participants.empty() )
        return false;
    if( territory.getBNpcs().size() != baseline )
      return false;

    // Enter an active Clever Girls, clear the opening wave and wait for the next schedule.
    auto& clever = pMgr->m_fates.at( 120 );
    const auto start = now + 1400000;
    pMgr->m_nextRoll = start + 100000;
    pMgr->activate( clever, start );
    pPlayer->setPos( clever.definition.position, false );
    territory.updateActorPosition( *pPlayer );
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_INIT_RETURN, 120, 0 );
    auto anoles = [ & ] {
      std::vector< Entity::BNpcPtr > result;
      for( const auto& pActor : pPlayer->getInRangeActors() )
      {
        auto pNpc = pActor->getAsBNpc();
        if( !pNpc || pNpc->getFateId() != 120 || pNpc->getBNpcNameId() != 120 || !pNpc->isAlive() )
          continue;
        NpcSpawnPacket spawn( *pNpc, *pPlayer );
        if( spawn.data().FATE == 120 && spawn.data().LayoutId == 3824728 && !spawn.data().PermissionInvisibility &&
            !( spawn.data().Flag & 8 ) && pPlayer->isActorSpawnIdValid( spawn.data().Index ) && pPlayer->canInteractWithFate( *pNpc ) )
          result.push_back( pNpc );
      }
      return result;
    };
    const auto opening = anoles();
    if( opening.size() != 3 )
    {
      Logger::error( "Clever Girls expected three visible Anoles, found {}", opening.size() );
      return false;
    }
    for( const auto& pNpc : opening )
    {
      pMgr->onDeath( *pNpc );
      territory.removeActor( pNpc );
    }
    for( uint32_t elapsed = 250; elapsed <= 12500; elapsed += 250 )
      pMgr->update( start + elapsed );
    if( clever.progress != 25 || anoles().size() != 3 )
      return false;

    // A transfer can happen with both an active context and a pending initialization.
    pMgr->activate( hogs, start + 13000 );
    if( !hogs.participants.count( pPlayer->getId() ) || pPlayer->getFateId() != 120 )
      return false;
    pMgr->clearPlayer( *pPlayer );
    if( pPlayer->getFateId() || !clever.participants.empty() ||
        !hogs.participants.empty() || !pMgr->m_directorPlayers.empty() )
      return false;
    territory.removeActor( pPlayer );
    if( territory.getBNpcs().size() != baseline )
      return false;
    pPlayer->setLevel( 20 );
    territory.pushActor( pPlayer );
    pMgr->activate( clever, start + 14000 );
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_INIT_RETURN, 120, 0 );
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_LEVEL_SYNC, 120, 1 );
    if( clever.progress || pPlayer->getFateId() != 120 || anoles().size() != 3 )
      return false;

    const auto expires = clever.started + clever.config().duration * 1000ULL;
    pMgr->m_nextRoll = expires + 10000;
    pMgr->update( expires - 250 );
    if( pPlayer->getLevelSync() != clever.config().syncLevel || !clever.pEncounter )
      return false;
    const auto remaining = anoles();
    if( remaining.empty() )
      return false;
    clever.onDeath( *remaining.front(), expires );
    if( clever.completed || clever.progress )
      return false;
    pMgr->update( expires );
    pMgr->handleCommand( *pPlayer, PacketCommand::FATE_SYNC_CONTEXT_WORK, 120, 0 );
    if( pPlayer->getLevelSync() || pPlayer->getFateId() || clever.pEncounter || !clever.participants.empty() ||
        clever.isInitialized( pPlayer->getId() ) || territory.getBNpcs().size() != baseline )
      return false;
    territory.removeActor( pPlayer );
    Logger::info( "Clever Girls spawns, reinforcements, transfer, re-entry and synced timeout passed" );
    for( auto& [ id, fate ] : pMgr->m_fates )
    {
      if( fate.pEncounter || !fate.participants.empty() )
        return false;
      fate.nextStart = 0;
    }
    pMgr->m_nextUpdate = 0;
    if( territory.getBNpcs().size() != baseline )
      return false;
    Logger::info( "FATE rotation, range exit, timeout and zone cleanup passed" );
    return true;
  }
}// namespace Sapphire::World::Manager
