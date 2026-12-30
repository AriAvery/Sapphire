#include "FateSmokeTest.h"
#include "LivingWorld.h"
#include "AdventurerLife.h"
#include "OfflineRules.h"

#include <filesystem>
#include <fstream>

#include <Actor/EventObject.h>
#include <Database/DatabaseDef.h>
#include <Inventory/Item.h>
#include <Navi/NaviProvider.h>
#include <AI/Controller/Controller.h>
#include <AI/EnemySkills.h>
#include <Action/Action.h>
#include <Actor/Player.h>
#include <Event/EventDefs.h>
#include <Manager/EventMgr.h>
#include <Manager/FateMgr.h>
#include <Manager/TaskMgr.h>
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
    for( uint8_t job : { 1, 2, 3, 4, 5, 6, 7, 26, 29 } )
    {
      using AdventurerLife::canRoam;
      if( canRoam( 141, job, 7, 5 ) != ( job == 1 || job == 2 || job == 7 ) ||
          canRoam( 148, job, 14, 14 ) != ( job >= 4 && job <= 6 ) ||
          canRoam( 134, job, 1, 0 ) != ( job == 3 || job == 26 || job == 29 ) ||
          !canRoam( 148, job, 7, 15 ) || !canRoam( 141, job, 15, 5 ) || !canRoam( 155, job, 7, 5 ) )
        return false;
    }
    Logger::info( "Regional visitor guilds, level 15 travel and higher-level pockets passed" );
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
    const auto checkPrize = []( Fate& fate, Entity::Player& player, uint64_t score, uint32_t item, uint32_t count,
                               std::vector< ItemPtr >& prizeStacks ) {
      auto& config = fate.definition.fate;
      const auto saved = config;
      config.exp = config.gil = config.seals = 0;
      fate.reward( player, score );
      config = saved;
      auto stack = player.getItemAt( Common::Bag0, 0 );
      if( stack && stack->getId() == item && !player.getCharacterId() &&
          std::find( prizeStacks.begin(), prizeStacks.end(), stack ) == prizeStacks.end() )
        prizeStacks.push_back( stack );
      return count ? stack && stack->getId() == item && stack->getStackSize() == count : !stack;
    };
    const auto cleanupPrizeStacks = []( const std::vector< ItemPtr >& prizeStacks ) {
      auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
      for( const auto& stack : prizeStacks )
        db.execute( "DELETE FROM charaglobalitem WHERE CharacterId = 0 AND catalogId = " +
                    std::to_string( stack->getId() ) + " AND itemId = " + std::to_string( stack->getUId() ) );
    };
    auto pPlayer = std::make_shared< TestPlayer >();
    pPlayer->setId( 0x10000123 );
    pPlayer->setTerritoryId( territory.getGuId() );
    const auto now = Common::Util::getTimeMs();
    const auto baseline = territory.getBNpcs().size();
    bool matchingActionRule = false;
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
        if( fate.config().introDialogue && !fate.config().escortPathId )
        {
          auto starter = fate.pEncounter->getBNpc( fate.config().startLayout );
          if( fate.status != Common::FateStatus::Preparing || !starter || !starter->isAlive() )
            return false;
          pPlayer->setPos( starter->getPos(), false );
          fate.participants[ pPlayer->getId() ].initialized = true;
          pRotation->handleCommand( *pPlayer, PacketCommand::FATE_START, id, starter->getId() );
          fate.participants.erase( pPlayer->getId() );
          if( fate.status != Common::FateStatus::Active )
          {
            Logger::error( "Regional FATE {} could not be accepted at layout {}", id, fate.config().startLayout );
            return false;
          }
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
          if( id == 556 )
          {
            auto& events = Common::Service< EventMgr >::ref();
            auto select = [ & ]( uint32_t target ) {
              gatherer->changeTarget( target );
              pRotation->updatePlayer( fate, *gatherer );
              return gatherer->getEvent( Common::FATE_DIRECTOR_ID );
            };
            auto away = collector->getPos();
            away.x += 8.f;
            gatherer->setPos( away, false );
            if( select( collector->getId() ) )
              return false;
            gatherer->setPos( collector->getPos(), false );
            if( select( collector->getId() + 1 ) )
              return false;
            auto prompt = select( collector->getId() );
            if( !prompt || !prompt->hasPlayedScene() || prompt->getActorId() != collector->getId() ||
                !prompt->getScenePlayParams()->getParams( Fate::Introduction ) )
              return false;
            events.handleReturnEventScene( *gatherer, Common::FATE_DIRECTOR_ID, Fate::Introduction, 0, 0, {} );
            if( fate.status != Common::FateStatus::Preparing || select( collector->getId() ) ||
                select( Common::INVALID_GAME_OBJECT_ID ) || !select( collector->getId() ) )
              return false;
            pRotation->handleCommand( *gatherer, PacketCommand::FATE_START, id, collector->getId() );
            events.handleReturnEventScene( *gatherer, Common::FATE_DIRECTOR_ID, Fate::Introduction, 0, 0, {} );
            if( fate.status != Common::FateStatus::Active )
              return false;
            Logger::info( "Core Blimey target, decline, retry and accept passed" );
          }
          else if( id == 180 || id == 472 )
          {
            auto& events = Common::Service< EventMgr >::ref();
            pRotation->interact( *gatherer );
            auto away = collector->getPos();
            away.x += 8.f;
            gatherer->setPos( away, false );
            events.handleReturnEventScene( *gatherer, Common::FATE_DIRECTOR_ID, Fate::Introduction, 0, 0, {} );
            if( fate.status != Common::FateStatus::Preparing )
              return false;
            gatherer->setPos( collector->getPos(), false );
            pRotation->interact( *gatherer );
            events.handleReturnEventScene( *gatherer, Common::FATE_DIRECTOR_ID, Fate::Introduction, 0, 0, {} );
            if( fate.status != Common::FateStatus::Active )
            {
              Logger::error( "Plain FATE introduction {} failed to start", id );
              return false;
            }
          }
          else
            pRotation->start( fate, now );
          if( fate.objects.size() != collection->positions.size() || fate.objects.empty() ||
              gatherer->getFateId() != id )
            return false;
          auto node = fate.objects.begin();
          for( uint32_t n = 0; n < fate.config().goal; ++n )
          {
            gatherer->setPos( node->second->getPos(), false );
            const auto time = now + n * collection->reuseSeconds * 1000ULL;
            if( id == 346 && n == 0 )
            {
              const auto& participant = fate.participants.at( gatherer->getId() );
              const auto pos = node->second->getPos();
              auto away = pos;
              away.x += 8.f;
              auto select = [&]( uint64_t target ) {
                gatherer->changeTarget( target );
                pRotation->updatePlayer( fate, *gatherer );
                return gatherer->getCurrentAction();
              };
              auto idle = [&] {
                return !gatherer->getCurrentAction() && !gatherer->getEventCount() && !gatherer->isOccupiedByEvent();
              };

              gatherer->setPos( away, false );
              if( select( node->first ) || !idle() )
                return false;
              gatherer->setPos( pos, false );
              auto action = select( node->first );
              if( !action || action->getId() != 6 || action->getCastTime() != 2000 || participant.itemCount ||
                  select( node->first ) != action )
                return false;
              action->interrupt();
              gatherer->setCurrentAction( nullptr );
              if( !idle() || select( node->first ) || participant.itemCount )
                return false;

              select( Common::INVALID_GAME_OBJECT_ID );
              action = select( ( 1ULL << 32 ) | node->second->getInstanceId() );
              if( !action )
                return false;
              gatherer->setPos( away, false );
              action->execute();
              gatherer->setCurrentAction( nullptr );
              if( !idle() || participant.itemCount )
                return false;

              gatherer->setPos( pos, false );
              select( Common::INVALID_GAME_OBJECT_ID );
              action = select( node->first );
              if( !action || participant.itemCount )
                return false;
              action->execute();
              gatherer->setCurrentAction( nullptr );
              if( !idle() || select( node->first ) || participant.itemCount != 1 || fate.progress )
                return false;
              Logger::info( "The Cores (346) ground pickup, interruption, distance recheck and retry passed" );
            }
            else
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
          if( id == 556 )
          {
            pRotation->updatePlayer( fate, *gatherer );
            auto request = gatherer->getEvent( Common::FATE_DIRECTOR_ID );
            if( !request || request->getActorId() != collector->getId() ||
                !request->hasPlayedScene() || !request->getScenePlayParams()->getParams( Fate::Request ) )
              return false;
            Common::Service< EventMgr >::ref().handleReturnEventScene(
                *gatherer, Common::FATE_DIRECTOR_ID, Fate::Request, 0, 0, {} );
            pRotation->updatePlayer( fate, *gatherer );
            if( gatherer->getEventCount() )
              return false;
          }
          if( !fate.deliver( *gatherer, collector->getId(), collection->item, fate.config().goal, now ) )
            return false;
          pRotation->clearPlayer( *gatherer );
        }
        else if( auto layout = fate.config().trackHpLayout )
        {
          auto pBoss = fate.pEncounter->getBNpc( layout );
          if( !pBoss || pBoss->getFateId() != id || !pBoss->isAlive() )
            return false;
          if( defender && ( !pBoss->hateListHasActor( defender ) || pBoss->hateListGetValue( defender ) != 1 ) )
          {
            Logger::error( "FATE {} initial boss enmity toward defense target is incorrect", id );
            return false;
          }
          if( id == 331 )
          {
            auto sergeant = fate.pEncounter->getBNpc( fate.config().startLayout );
            if( !sergeant || !sergeant->isAlive() || sergeant->getAutoAttackId() != 870 ||
                sergeant->hateListGetHighest() != pBoss ||
                !pBoss->hateListHasActor( sergeant ) || sergeant->hasFlag( Entity::AutoAttackDisabled ) )
              return false;
          }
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
            if( id == 344 && !wave )
            {
              // Fight one goblin while a different one casts Firecracker Shower.
              auto observer = std::make_shared< TestPlayer >();
              observer->setId( 0x10000129 );
              observer->setTerritoryId( pZone->getGuId() );
              observer->setTerritoryTypeId( area );
              observer->setClassJob( Common::ClassJob::Gladiator );
              observer->setLevel( 8 );
              observer->setConnected( true );
              observer->setLoadingComplete( true );
              // The simulation restores the crowd agent's position. Spawn
              // around the arena centre so the visitor joins even on an edge pull.
              observer->setPos( fate.definition.position, false );
              observer->addInRangeActor( enemies.front() );
              VisitorRules visitors{ 0, 1, false };
              LivingWorld::simulate( *observer, 1000, visitors );
              auto visitor = LivingWorld::visitor( *observer, 0 );
              auto fail = []( int line ) {
                Logger::error( "Deface the Facts visitor damage failed at {}", line );
                return false;
              };
              if( !visitor || enemies.size() < 2 )
                return fail( __LINE__ );
              // This synthetic visitor can roll a high-level tank. Dropping
              // only the level to 8 leaves enough defence to absorb the
              // entire hit. Test target eligibility without random armour.
              visitor->setLevel( 8 );
              for( uint16_t slot = Common::OffHand; slot < Common::SoulCrystal; ++slot )
                if( auto item = visitor->getItemAt( Common::GearSet0, slot ) )
                  item->setDurability( 0 );
              visitor->calculateStats();
              visitor->resetHp();
              visitor->setPos( enemies.front()->getPos(), false );
              LivingWorld::simulate( *observer, 4000, visitors );
              auto caster = enemies[ 1 ];
              if( visitor->getFateId() != id || !visitor->canResolveAction( *enemies.front() ) ||
                  caster->canResolveAction( *visitor ) )
                return fail( __LINE__ );
              observer->addInRangeActor( caster );
              if( !caster->canResolveAction( *visitor ) || visitor->canResolveAction( *caster ) ||
                  caster->hateListHasActor( visitor ) )
                return fail( __LINE__ );
              auto shower = Action::make_Action( caster, 407, 0 );
              shower->setTargetId( caster->getId() );
              shower->setPos( caster->getPos() );
              if( !shower->init( 0, AI::EnemySkills::catalogueEffect( 407 ) ) )
                return fail( __LINE__ );
              auto hit = [&] {
                std::vector< Entity::CharaPtr > targets;
                shower->snapshotAffectedActors( targets );
                return std::find( targets.begin(), targets.end(), visitor ) != targets.end();
              };
              visitor->setPos( caster->getPos() + Common::Vector3{ 10.f, 0.f, 0.f }, false );
              if( hit() )
                return fail( __LINE__ );
              visitor->setPos( caster->getPos() + Common::Vector3{ 1.f, 0.f, 0.f }, false );
              if( !hit() )
                return fail( __LINE__ );
              const auto hp = visitor->getHp();
              shower->setCastTime( 0 );
              shower->start();
              auto& tasks = Common::Service< TaskMgr >::ref();
              const auto impact = Common::Util::getTimeMs();
              tasks.update( impact );
              tasks.update( impact + 3000 );
              // Firecracker Shower applies Stun only. Bomb Toss deals damage around a targeted crate.
              if( !visitor->hasStatusEffect( 2 ) || visitor->getHp() != hp )
                return fail( __LINE__ );
              auto crate = caster->hateListGetHighest();
              if( !crate )
                return fail( __LINE__ );
              if( !caster->isInRangeSet( crate ) )
                caster->addInRangeActor( crate );
              auto bomb = Action::make_Action( caster, 405, 0 );
              bomb->setTargetId( crate->getId() );
              bomb->setPos( crate->getPos() );
              if( !bomb->init( 0, AI::EnemySkills::catalogueEffect( 405 ) ) )
                return fail( __LINE__ );
              visitor->setPos( crate->getPos() + Common::Vector3{ 1.f, 0.f, 0.f }, false );
              bomb->setCastTime( 0 );
              bomb->start();
              const auto thrown = Common::Util::getTimeMs();
              tasks.update( thrown );
              tasks.update( thrown + 3000 );
              if( visitor->getHp() >= hp )
              {
                Logger::error( "Bomb Toss hit {} targets, interrupted {}, visitor hp {} -> {}, caster allowed {}",
                               bomb->getHitCharas().size(), bomb->isInterrupted(), hp, visitor->getHp(),
                               caster->canResolveAction( *visitor ) );
                return fail( __LINE__ );
              }
              Logger::info( "Goblin stun and Bomb Toss hit another goblin's visitor for {} HP", hp - visitor->getHp() );
              LivingWorld::logout( *observer );
              if( caster->canResolveAction( *visitor ) )
                return fail( __LINE__ );
            }
            if( std::any_of( enemies.begin(), enemies.end(), [ & ]( const auto& npc )
            {
              auto action = fate.definition.actions.find( npc->getBNpcNameId() );
              return action != fate.definition.actions.end() &&
                     std::any_of( action->second.begin(), action->second.end(), [ & ]( const auto& rule )
                     {
                       return rule.baseId == npc->getBNpcBaseId();
                     } );
            } ) )
              matchingActionRule = true;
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
            if( id == 374 )
            {
              auto nav = pZone->getNaviProvider();
              if( !nav || !defender || enemies.size() != 3 || fate.config().goal != 9 )
                return false;
              for( const auto& npc : enemies )
                if( npc->getPos().x > defender->getPos().x - 20.f ||
                    npc->getPos().z < defender->getPos().z + 20.f ||
                    npc->hateListGetHighest() != defender ||
                    !nav->isPointReachable( npc->getPos(), defender->getPos() ) )
                  return false;
              auto reached = [&]( const auto& npc ) {
                return Common::Util::distance( npc->getPos(), defender->getPos() ) < 8.f;
              };
              for( uint64_t elapsed = 100; elapsed <= 20000; elapsed += 100 )
              {
                nav->update( 0.1f );
                for( const auto& npc : enemies )
                  npc->update( now + wave * 30000ULL + elapsed );
                if( std::all_of( enemies.begin(), enemies.end(), reached ) )
                  break;
              }
              if( !std::all_of( enemies.begin(), enemies.end(), reached ) )
              {
                Logger::error( "Wrecked Rats wave {} failed to reach the guard", wave + 1 );
                return false;
              }
              Logger::info( "Wrecked Rats wave {} reached the guard from the southwest", wave + 1 );
            }
            if( id == 375 )
            {
              auto nav = pZone->getNaviProvider();
              const auto center = fate.definition.position;
              const auto radius = fate.definition.position2.x;
              std::vector< Entity::BNpcPtr > guards;
              for( auto layout : { 4104388u, 4106014u } )
                if( auto guard = fate.pEncounter->getBNpc( layout ); guard && guard->isAlive() )
                  guards.push_back( guard );
              auto failed = [&]( int line ) {
                Logger::error( "Survivor Rats wave {} failed at {}, first attacker z {}, guards {} first z {}",
                               wave + 1, line, enemies.front()->getPos().z, guards.size(),
                               guards.empty() ? 0.f : guards.front()->getPos().z );
                return false;
              };
              if( !nav || enemies.size() != 4 || guards.size() + wave != 2 || fate.config().goal != 12 )
                return failed( __LINE__ );
              for( const auto& guard : guards )
              {
                if( guard->getBNpcType() != Common::BNpcType::Friendly ||
                    ( !wave && guard->getPos().z <= center.z + radius ) ||
                    std::count_if( enemies.begin(), enemies.end(), [&]( const auto& npc ) {
                      return npc->hateListGetHighest() == guard && guard->hateListHasActor( npc ) &&
                             nav->isPointReachable( npc->getPos(), guard->getPos() );
                    } ) != enemies.size() / guards.size() )
                  return failed( __LINE__ );
              }
              for( const auto& npc : enemies )
                if( npc->getPos().z >= center.z - radius || !nav->isAgentNavigable( npc->getAgentId() ) )
                  return failed( __LINE__ );

              // Exercise actual controller movement, including the last wave
              // after both guards have fallen, before the normal range checks.
              auto reached = [&]( const auto& npc ) {
                if( Common::Util::distance( npc->getPos(), center ) >= 28.f )
                  return false;
                if( wave || npc->getBNpcType() == Common::BNpcType::Friendly )
                  return true;
                auto target = npc->hateListGetHighest();
                return target && Common::Util::distance( npc->getPos(), target->getPos() ) < 9.f;
              };
              for( uint64_t elapsed = 100; elapsed <= 20000; elapsed += 100 )
              {
                nav->update( 0.1f );
                for( const auto& npc : enemies )
                  npc->update( now + wave * 30000ULL + elapsed );
                for( const auto& guard : guards )
                  guard->update( now + wave * 30000ULL + elapsed );
                if( std::all_of( enemies.begin(), enemies.end(), reached ) &&
                    std::all_of( guards.begin(), guards.end(), reached ) )
                  break;
              }
              if( !std::all_of( enemies.begin(), enemies.end(), reached ) ||
                  !std::all_of( guards.begin(), guards.end(), reached ) )
                return failed( __LINE__ );
              if( !guards.empty() )
              {
                guards.front()->setHp( 0 );
                pRotation->onDeath( *guards.front() );
                if( fate.failed || fate.completed != 4 * wave )
                  return failed( __LINE__ );
              }
              Logger::info( "Survivor Rats wave {} reached the battlefield, surviving guards = {}", wave + 1, guards.size() );
            }
            for( const auto& npc : enemies )
            {
              if( defender && !npc->hateListHasActor( defender ) )
                return false;
              pPlayer->setPos( npc->getPos(), false );
              if( !npc->isAlive() || !fate.inRange( *pPlayer ) )
                return false;
              if( id == 344 )
              {
                auto guard = npc->hateListGetHighest();
                if( !guard || guard->getId() != npc->getTargetId() || npc->hateListGetHighestValue() != 1 ||
                    guard->getMaxHp() != 420 || fate.defenseRemaining != 3 )
                  return false;
                pPlayer->setFateId( id );
                npc->onActionHostile( pPlayer, 5 );
                if( npc->getTargetId() != pPlayer->getId() || npc->hateListGetHighest() != pPlayer )
                {
                  Logger::error( "Deface the Facts attacker did not switch to the player" );
                  return false;
                }
                npc->deaggro( pPlayer );
                pPlayer->setFateId( 0 );
                if( npc->getTargetId() != guard->getId() )
                  return false;
              }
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
          const auto total = fate.defenseTotal;
          auto remaining = total;
          auto counterMatches = [&] {
            FateContextWorkPacket packet( pPlayer->getId(), id, fate.progress, fate.defenseTotal, fate.defenseRemaining );
            return packet.data().work[ 1 ] == total && packet.data().work[ 2 ] == remaining &&
                   packet.data().progress == 0;
          };
          if( !counterMatches() || ( id == 344 && total != 3 ) )
            return false;
          for( const auto& actor : fate.definition.participants )
          {
            if( actor.onDefeat.type != Encounter::FateDefeat::Type::Fail )
              continue;
            auto guard = fate.pEncounter->getBNpc( actor.layoutId );
            if( !guard || !guard->isAlive() )
              return false;
            pRotation->onDeath( *guard );
            pRotation->onDeath( *guard ); // Duplicate notification must not cost a second objective.
            if( remaining )
              --remaining;
            if( !counterMatches() || fate.failed != ( remaining == 0 ) || fate.progress )
              return false;
          }
          if( !fate.failed || remaining )
            return false;
          if( id == 344 )
            Logger::info( "Deface the Facts passed 3/3 through 0/3, player threat, fallback and objective HP" );
          pRotation->remove( fate );
        }
        if( pZone->getBNpcs().size() != count )
          return false;
      }
    }
    if( !matchingActionRule )
      return false;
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
      // Central Shroud 672 reserves the arena for 673, which cannot roll on its own.
      if( id == 672 )
      {
        if( !pMgr->m_followUps.count( 673 ) || pMgr->eligible( fate, fate.nextStart ) )
          return false;
        pMgr->m_followUps.erase( 673 );
      }
      const bool canRoll = fate.config().enabled && id != 673;
      if( pMgr->eligible( fate, now + 300001 ) || pMgr->eligible( fate, fate.nextStart ) != canRoll ||
          territory.getBNpcs().size() != baseline )
        return false;
      fate.nextStart = 0;
    }
    Logger::info( "Central Shroud FATE timeline smoke tests passed" );

    {
      // The regional loop can leave a failed encounter cooldown or pending Behemoth sequel behind.
      auto pBehemothZone = Common::Service< TerritoryMgr >::ref().getTerritoryByTypeId( 155 );
      auto pBehemothMgr = pBehemothZone ? pBehemothZone->getFateMgr() : nullptr;
      if( !pBehemothMgr || !pBehemothMgr->m_fates.count( 505 ) || !pBehemothMgr->m_fates.count( 506 ) )
        return false;
      auto& behemoth = pBehemothMgr->m_fates.at( 505 );
      auto& sequel = pBehemothMgr->m_fates.at( 506 );
      if( behemoth.pEncounter )
        pBehemothMgr->remove( behemoth );
      if( sequel.pEncounter )
        pBehemothMgr->remove( sequel );
      behemoth.nextStart = 0;
      sequel.nextStart = 0;
      pBehemothMgr->m_followUps.clear();

      pBehemothMgr->activate( behemoth, now );
      if( !behemoth.pEncounter )
        return false;
      pBehemothMgr->finish( behemoth, now, false );
      pBehemothMgr->remove( behemoth );
      if( !pBehemothMgr->m_followUps.empty() ||
          pBehemothMgr->tryStartSequel( now + 42000, 0 ) )
        return false;

      pBehemothMgr->activate( behemoth, now );
      auto pBoss505 = behemoth.pEncounter ? behemoth.pEncounter->getBNpc( behemoth.config().trackHpLayout ) : nullptr;
      if( !pBoss505 || !pBoss505->isAlive() )
        return false;
      const auto maxHp505 = pBoss505->getMaxHp();
      pBoss505->takeDamage( maxHp505, false );
      if( !pBoss505->isAlive() || pBoss505->getHp() < maxHp505 / 2 || pBoss505->getHp() > ( maxHp505 + 1 ) / 2 )
        return false;
      behemoth.updateObjective( now );
      if( behemoth.failed || behemoth.progress != 100 || behemoth.completed != behemoth.config().goal )
        return false;
      pBehemothMgr->finish( behemoth, now, true );
      const auto boss505Id = pBoss505->getId();
      if( pBehemothZone->getActiveBNpcByEntityId( boss505Id ) != pBoss505 || !pBoss505->isAlive() ||
          pBoss505->getHp() < maxHp505 / 2 || pBoss505->getHp() > ( maxHp505 + 1 ) / 2 ||
          !pBoss505->hasFlag( Entity::Untargetable ) ||
          pBoss505->getState() == Entity::BNpcState::Combat ||
          pBoss505->hateListGetHighest() || pBoss505->getCurrentAction() )
      {
        Logger::error( "Behemoth 505 did not remain visible and untargetable at half HP" );
        return false;
      }
      const auto retreatStart = pBoss505->getPos();
      auto behemothNav = pBehemothZone->getNaviProvider();
      for( uint64_t elapsed = 100; elapsed < 42000; elapsed += 100 )
      {
        if( elapsed == 1000 )
          pBehemothMgr->remove( behemoth );
        if( behemothNav )
          behemothNav->update( 0.1f );
        if( elapsed % 300 == 0 )
          pBehemothMgr->tryStartSequel( now + elapsed, 0 );
        const auto cell = pBoss505->getCellId();
        if( pBehemothZone->isCellActive( cell.x, cell.y ) )
          pBoss505->update( now + elapsed );
        if( pBoss505->getHp() != maxHp505 / 2 || pBoss505->getCurrentAction() )
        {
          Logger::error( "Behemoth 505 healed or attacked at {} ms", elapsed );
          return false;
        }
      }
      const auto end = pBoss505->getPos();
      Logger::info( "Behemoth retreat from {} {} {} to {} {} {}", retreatStart.x, retreatStart.y, retreatStart.z, end.x, end.y, end.z );
      if( sequel.pEncounter || !pBehemothZone->getActiveBNpcByEntityId( boss505Id ) )
        return false;
      if( Common::Util::distance( end, sequel.definition.position ) > 10.f )
      {
        Logger::error( "Behemoth did not reach the Dominion before the handoff" );
        return false;
      }
      if( !pBehemothMgr->m_followUps.count( 506 ) || pBehemothMgr->m_followUps.at( 506 ) != now + 42000ULL )
        return false;
      if( pBehemothMgr->tryStartSequel( now + 41999, 0 ) ||
          pBehemothMgr->tryStartSequel( now + 42000, pBehemothMgr->m_rotation.maxActive ) )
        return false;
      if( pBehemothZone->getActiveBNpcByEntityId( boss505Id ) )
        return false;
      if( !pBehemothMgr->tryStartSequel( now + 42000, 0 ) || !sequel.pEncounter )
        return false;
      auto pBoss506 = sequel.pEncounter->getBNpc( sequel.config().trackHpLayout );
      if( !pBoss506 || !pBoss506->isAlive() )
        return false;
      const auto maxHp506 = pBoss506->getMaxHp();
      if( pBoss506->getHp() < maxHp506 / 2 || pBoss506->getHp() > ( maxHp506 + 1 ) / 2 )
        return false;
      if( pBehemothMgr->eligible( behemoth, now + 42000 ) )
        return false;
      auto target = std::make_shared< TestPlayer >();
      target->setId( 0x10000126 );
      target->setTerritoryId( pBehemothZone->getGuId() );
      target->setTerritoryTypeId( 155 );
      target->initInventory();
      target->setClassJob( Common::ClassJob::Gladiator );
      target->setLevel( 50 );
      target->setLoadingComplete( true );
      target->setPos( pBoss506->getPos(), false );
      pBehemothZone->pushActor( target );
      target->setFateId( 506 );
      for( int index = 0; index < 5; ++index )
      {
        auto caster = pBoss506->getSubActor( "Charybdis" + std::to_string( index ) );
        if( !caster || !caster->actorId )
          return false;
        NpcSpawnPacket spawn( *pBoss506, *target, caster );
        if( spawn.data().NpcId != 570 || spawn.data().ModelCharaId != 480 || spawn.data().LayoutId ||
            !( spawn.data().Flag & 8 ) )
        {
          Logger::error( "Visible Behemoth helper {}", index );
          return false;
        }
      }
      target->addInRangeActor( pBoss506 );
      pBoss506->addInRangeActor( target );
      pBoss506->aggro( target );
      sequel.pEncounter->update( now + 43000 );
      sequel.pEncounter->update( now + 73000 );
      auto helper = pBoss506->getSubActor( "Charybdis0" );
      if( !helper || !helper->actorId || !helper->pAction || helper->pAction->getId() != 772 ||
          helper->pAction->getCastTime() != 4000 )
      {
        Logger::error( "Behemoth failed to place the first four-second Charybdis" );
        return false;
      }
      pBoss506->cancelSubActors();
      if( auto current = pBoss506->getCurrentAction() )
      {
        current->interrupt();
        pBoss506->setCurrentAction( nullptr );
      }
      pBoss506->takeDamage( maxHp506, false );
      if( !pBoss506->isAlive() || pBoss506->getHp() != 1 )
        return false;
      sequel.pEncounter->update( now + 74000 );
      if( pBoss506->getInvincibilityType() != Common::InvincibilityNone )
      {
        Logger::error( "Behemoth did not release its HP floor after Ecliptic Meteor" );
        return false;
      }
      // A retreat and an unfinished fight award nothing. Only a clear pays horns.
      std::vector< ItemPtr > prizeStacks;
      const bool retreatPayouts = checkPrize( behemoth, *target, 100, 6155, 0, prizeStacks ) &&
                                  checkPrize( sequel, *target, 100, 6155, 0, prizeStacks );
      sequel.completed = sequel.config().goal;
      const bool clearPayouts = checkPrize( sequel, *target, 25, 6155, 1, prizeStacks ) &&
                                checkPrize( sequel, *target, 50, 6155, 6, prizeStacks );
      cleanupPrizeStacks( prizeStacks );
      if( !retreatPayouts || !clearPayouts )
      {
        Logger::error( "Behemoth horn inventory payouts failed" );
        return false;
      }
      sequel.completed = 0;
      target->setFateId( 0 );
      pBehemothZone->removeActor( target );
      pBehemothMgr->finish( sequel, now + 74001, false );
      pBehemothMgr->remove( sequel );
      if( behemoth.pEncounter || sequel.pEncounter || !pBehemothMgr->m_followUps.empty() )
        return false;
      behemoth.nextStart = 0;
      sequel.nextStart = 0;
      Logger::info( "Coerthas Behemoth failure, half HP completion and delayed sequel passed" );
    }

    // Every seasonal pair must use the same arena, even when two openers share it.
    for( uint16_t zoneId : { 134, 135, 137, 138, 139, 140, 141, 145, 146, 147, 148, 152, 153, 154, 155, 156, 180 } )
    {
      auto zone = Common::Service< TerritoryMgr >::ref().getTerritoryByTypeId( zoneId );
      auto manager = zone->getFateMgr();
      for( auto& [ firstId, first ] : manager->m_fates )
      {
        const bool lightning = firstId == 655 || firstId == 656;
        const bool brick = firstId == 660 || ( firstId >= 666 && firstId <= 676 && firstId % 2 == 0 );
        const bool spriggan = firstId >= 679 && firstId <= 689 && firstId % 2 == 1;
        if( !lightning && !brick && !spriggan )
          continue;
        auto& second = manager->m_fates.at( firstId + ( lightning ? 2 : 1 ) );
        first.nextStart = second.nextStart = 0;
        if( !first.overlaps( second ) || manager->eligible( second, now ) )
          return false;
        manager->activate( first, now );
        manager->finish( first, now + 1000, true );
        manager->remove( first );
        if( manager->tryStartSequel( now + 10999, 0 ) || !manager->tryStartSequel( now + 11000, 0 ) ||
            !second.pEncounter || manager->eligible( first, now + 999999 ) )
        {
          Logger::error( "Seasonal FATE {} failed to hand off to {}", firstId, second.config().id );
          return false;
        }
        manager->remove( second );
        first.nextStart = second.nextStart = 0;
      }
    }
    Logger::info( "Seasonal FATE chain sites and delays passed" );

    // Core Blimey and The Ceruleum Road used to occupy both slots in
    // Northern Thanalan while waiting for someone to speak to their NPCs.
    {
      auto zone = Common::Service< TerritoryMgr >::ref().getTerritoryByTypeId( 147 );
      auto north = zone ? zone->getFateMgr() : nullptr;
      if( !north || north->m_rotation.maxActive != 2 )
        return false;
      auto& collector = north->m_fates.at( 556 );
      auto& escort = north->m_fates.at( 642 );
      auto& first = north->m_fates.at( 450 );
      auto& second = north->m_fates.at( 449 );
      for( auto& [ id, fate ] : north->m_fates )
      {
        if( fate.pEncounter )
          north->remove( fate );
        fate.nextStart = id == 556 || id == 642 || id == 450 || id == 449 ? 0 : now + 600000;
      }
      north->activate( collector, now );
      first.started = 1;
      second.started = 2;
      escort.started = 0;
      north->m_nextRoll = 0;
      if( collector.status != Common::FateStatus::Preparing || !north->eligible( escort, now ) )
        return false;
      for( unsigned turn = 0; turn < 8; ++turn )
      {
        auto& next = turn % 2 ? second : first;
        const auto time = now + turn * north->m_rotation.intervalMs;
        north->roll( time, 1 );
        if( next.status != Common::FateStatus::Active || escort.pEncounter ||
            collector.status != Common::FateStatus::Preparing )
          return false;
        north->remove( next );
      }
      north->remove( collector );
      // A running event leaves the other slot available for a starter.
      const auto later = now + 8 * north->m_rotation.intervalMs;
      north->activate( first, later );
      north->roll( later, 1 );
      if( escort.status != Common::FateStatus::Preparing || first.status != Common::FateStatus::Active )
        return false;
      north->remove( escort );
      north->remove( first );
      for( auto& [ id, fate ] : north->m_fates )
        fate.nextStart = fate.started = 0;
      north->m_nextRoll = 0;
      Logger::info( "Northern Thanalan rotation with waiting starters passed" );
    }

    // ARR chains must wait for delayed activation, then respect any native starter.
    struct ChainStep
    {
      uint16_t from;
      uint16_t to;
      bool success;
    };
    struct ChainCase
    {
      uint16_t zone;
      std::initializer_list< ChainStep > steps;
    };
    const ChainCase chainCases[] = {
      { 155, { { 501, 502, true }, { 502, 503, true } } },
      { 155, { { 501, 502, true }, { 502, 504, false } } },
      { 145, { { 191, 192, true }, { 192, 193, true }, { 193, 194, true } } },
      { 145, { { 191, 192, true }, { 192, 195, false } } },
      { 145, { { 191, 192, true }, { 192, 193, true }, { 193, 195, false } } },
      { 145, { { 191, 192, true }, { 192, 193, true }, { 193, 194, true }, { 194, 195, false } } },
      { 147, { { 643, 644, true }, { 644, 645, true }, { 645, 646, true } } },
      { 138, { { 568, 569, true } } },
      { 138, { { 570, 571, true } } },
      { 153, { { 159, 160, true }, { 160, 161, true }, { 161, 162, true }, { 162, 161, true } } }
    };
    auto testChain = [ & ]( const ChainCase& chain ) -> bool
    {
      auto zone = Common::Service< TerritoryMgr >::ref().getTerritoryByTypeId( chain.zone );
      auto manager = zone ? zone->getFateMgr() : nullptr;
      if( !manager || !chain.steps.size() )
        return false;
      const auto headId = chain.steps.begin()->from;
      const auto finalId = ( chain.steps.end() - 1 )->to;
      if( !manager->m_fates.count( headId ) || !manager->m_fates.count( finalId ) )
        return false;
      // Clear leftovers from the regional and Behemoth passes in this territory.
      for( auto& [ id, fate ] : manager->m_fates )
      {
        if( fate.pEncounter )
          manager->remove( fate );
        fate.nextStart = 0;
      }
      manager->m_followUps.clear();
      manager->m_nextRoll = 0;

      const auto introDialogueFor = []( uint16_t id ) -> uint16_t
      {
        if( id == 195 )
          return 33;
        if( id == 501 )
          return 144;
        if( id == 643 )
          return 175;
        if( id == 644 )
          return 178;
        return 0;
      };
      auto& head = manager->m_fates.at( headId );
      uint64_t time = now;
      for( const auto& step : chain.steps )
        if( manager->eligible( manager->m_fates.at( step.to ), time ) )
          return false;
      manager->activate( head, time );
      if( !head.pEncounter )
        return false;
      // Keep the same player in the zone. Removing the last actor abandons a chain.
      std::shared_ptr< TestPlayer > actor;
      uint32_t previousStarter = 0;
      const auto enterStage = [ & ]( uint16_t id ) {
        auto& from = manager->m_fates.at( id );
        const auto expectedDialogue = introDialogueFor( id );
        if( from.config().introDialogue != expectedDialogue )
          return false;
        if( expectedDialogue )
        {
          auto npc = from.pEncounter->getBNpc( from.config().startLayout );
          if( !npc || from.status != Common::FateStatus::Preparing || from.startEpoch )
            return false;
          if( !actor )
          {
            actor = std::make_shared< TestPlayer >();
            actor->setId( 0x10000188 );
            actor->setTerritoryId( zone->getGuId() );
            actor->setTerritoryTypeId( chain.zone );
            actor->initInventory();
            actor->setClassJob( Common::ClassJob::Gladiator );
            actor->setLevel( from.config().level );
            actor->setLoadingComplete( true );
            actor->setPos( npc->getPos(), false );
            zone->pushActor( actor );
          }
          else
            actor->setPos( npc->getPos(), false );
          manager->updatePlayer( from, *actor );
          auto accept = [ & ]( uint32_t entity ) {
            manager->handleCommand( *actor, PacketCommand::FATE_START, id, entity );
          };
          accept( npc->getId() );
          manager->handleCommand( *actor, PacketCommand::FATE_INIT_RETURN, id, 0 );
          manager->handleCommand( *actor, PacketCommand::FATE_INIT_CHARACTER_RETURN, npc->getId(), 0 );
          accept( npc->getId() + 1 );
          if( previousStarter && previousStarter != npc->getId() )
            accept( previousStarter );
          previousStarter = npc->getId();
          auto away = npc->getPos();
          away.x += 7.f;
          actor->setPos( away, false );
          accept( npc->getId() );
          actor->setPos( npc->getPos(), false );
          auto& events = Common::Service< EventMgr >::ref();
          auto checkScene = [ & ]( uint16_t scene, uint32_t row ) {
            events.eventStart( *actor, npc->getId(), Common::FATE_DIRECTOR_ID, Event::EventHandler::Talk, 0, 0 );
            manager->onTalk( *actor, npc->getId() );
            auto event = actor->getEvent( Common::FATE_DIRECTOR_ID );
            auto params = event && event->hasPlayedScene() ? event->getScenePlayParams()->getParams( scene ) : nullptr;
            // EventPlayPacket2 consumes and clears the scene vector when serializing.
            const auto configured = scene == Fate::Introduction ? from.config().introDialogue : from.config().activeDialogue;
            return params && params->empty() && row == configured && event->getActorId() == npc->getId();
          };
          auto close = [ & ]( uint16_t scene ) {
            events.handleReturnEventScene( *actor, Common::FATE_DIRECTOR_ID, scene, 0, 0, {} );
          };
          if( !checkScene( Fate::Introduction, expectedDialogue ) || from.status != Common::FateStatus::Preparing )
          {
            Logger::error( "FATE {} could not open its starter prompt {} while preparing", id, expectedDialogue );
            return false;
          }
          close( Fate::Introduction ); // Decline, then talk again.
          if( from.status != Common::FateStatus::Preparing || !checkScene( Fate::Introduction, expectedDialogue ) )
            return false;
          accept( npc->getId() );
          close( Fate::Introduction );
          const auto startedAt = from.started;
          accept( npc->getId() );
          if( from.status != Common::FateStatus::Active || startedAt != from.started )
            return false;
          if( id == 643 )
          {
            if( !checkScene( Fate::Dialogue, 176 ) )
              return false;
            close( Fate::Dialogue );
          }
          Logger::info( "FATE {} starter {} prompt {}, rejection, retry and acceptance passed", id,
                        from.config().startLayout, expectedDialogue );
        }
        return from.status == Common::FateStatus::Active;
      };
      uint16_t current = headId;
      for( const auto& step : chain.steps )
      {
        if( step.from != current || !enterStage( current ) )
          return false;
        auto& from = manager->m_fates.at( current );
        const auto finishAt = time + 1000;
        manager->finish( from, finishAt, step.success );
        manager->remove( from );
        auto& next = manager->m_fates.at( step.to );
        const uint64_t due = finishAt + 10000;
        // Hive defenses repeat. Even a queued defense waits for its own cooldown.
        const auto ready = std::max( due, next.nextStart );
        if( manager->m_followUps.size() != 1 || !manager->m_followUps.count( step.to ) || manager->m_followUps.at( step.to ) != due ||
            manager->tryStartSequel( ready - 1, 0 ) || next.pEncounter ||
            !manager->tryStartSequel( ready, 0 ) || !next.pEncounter )
          return false;
        current = step.to;
        time = ready;
      }
      if( current != finalId || !enterStage( current ) )
        return false;
      auto& finalFate = manager->m_fates.at( finalId );
      uint64_t blockedAt = time + 1;
      for( const auto& [ id, fate ] : manager->m_fates )
        blockedAt = std::max( blockedAt, fate.nextStart + 1 );
      if( manager->eligible( head, blockedAt ) )
        return false;
      manager->finish( finalFate, time + 1000, finalId != 161 );
      if( !manager->m_followUps.empty() )
        return false;
      manager->remove( finalFate );
      if( actor )
        zone->removeActor( actor );
      for( auto& [ id, fate ] : manager->m_fates )
        fate.nextStart = 0;
      manager->m_followUps.clear();
      manager->m_nextRoll = 0;
      return true;
    };
    for( const auto& chain : chainCases )
      if( !testChain( chain ) )
      {
        Logger::error( "ARR FATE chain handoff test failed in territory {}", chain.zone );
        return false;
      }
    Logger::info( "ARR FATE chain handoffs and failure branches passed" );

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
    if( !odin || odin->getBNpcNameId() != 887 || odin->getBNpcBaseId() != 882 || odin->getLevel() != 50 ||
        odin->getAutoAttackId() != 777 ||
        east->eligible( easternSite, expiresAt - 1 ) || !east->eligible( easternSite, expiresAt ) )
      return false;
    const auto& odinActions = centralSite.definition.actions.at( 887 );
    const bool lowHpAction780 = std::any_of( odinActions.begin(), odinActions.end(), []( const auto& rule ) {
      return rule.baseId == 882 && rule.once && rule.hpMax == 5 && rule.initialDelayMs == 0 &&
             std::find( rule.rotation.begin(), rule.rotation.end(), 780u ) != rule.rotation.end();
    } );
    if( !lowHpAction780 )
    {
      Logger::error( "Steel Reign definition does not schedule action 780" );
      return false;
    }
    const auto* pAction770 = Sapphire::World::AI::EnemySkills::catalogueEffect( 770 );
    bool stun = false;
    if( pAction770 )
      for( const auto& status : pAction770->statuses.target )
        if( status.id == 2 )
          stun = true;
    if( !pAction770 || pAction770->potency != 115 || !stun )
    {
      Logger::error( "Enemy skill catalogue action 770 lost its potency 115 stun" );
      return false;
    }
    // Exercise the scheduler and the installed Action sheet at the threshold.
    auto challenger = std::make_shared< TestPlayer >();
    challenger->setId( 0x10000125 );
    challenger->setTerritoryId( territory.getGuId() );
    challenger->setTerritoryTypeId( territory.getTerritoryTypeId() );
    challenger->initInventory();
    challenger->setClassJob( Common::ClassJob::Gladiator );
    challenger->setLevel( 50 );
    challenger->setLoadingComplete( true );
    challenger->setPos( odin->getPos(), false );
    territory.pushActor( challenger );
    challenger->setFateId( 196 );
    NpcSpawnPacket odinSpawn( *odin, *challenger );
    if( odinSpawn.data().Mount.Id != 42 )
      return false;
    challenger->addInRangeActor( odin );
    const auto centre = challenger->getPos();
    auto leftPos = centre;
    leftPos.x -= 8.0f;
    auto rightPos = centre;
    rightPos.x += 8.0f;
    auto addChallenger = [ & ]( uint32_t id, const auto& pos ) {
      auto player = std::make_shared< TestPlayer >();
      player->setId( id );
      player->setTerritoryId( territory.getGuId() );
      player->setTerritoryTypeId( territory.getTerritoryTypeId() );
      player->initInventory();
      player->setClassJob( Common::ClassJob::Gladiator );
      player->setLevel( 50 );
      player->setLoadingComplete( true );
      player->setPos( pos, false );
      territory.pushActor( player );
      player->setFateId( 196 );
      player->addInRangeActor( odin );
      odin->addInRangeActor( player );
      return player;
    };
    auto leftChallenger = addChallenger( 0x10000126, leftPos );
    auto rightChallenger = addChallenger( 0x10000127, rightPos );
    odin->addInRangeActor( challenger );
    odin->aggro( challenger );
    odin->setHp( odin->getMaxHp() * 40 / 100 );
    centralSite.pEncounter->update( now + 1000 );
    auto throwCast = odin->getCurrentAction();
    if( !throwCast || throwCast->getId() != 778 || throwCast->getCastTime() != 2000 )
    {
      Logger::error( "Steel Reign failed to start Gungnir" );
      return false;
    }
    throwCast->execute();
    odin->setCurrentAction( nullptr );
    leftChallenger->setPos( centre, false );
    rightChallenger->setPos( centre, false );
    const auto spear = [ & ]() -> Entity::BNpcPtr {
      for( const auto& [ id, npc ] : territory.getBNpcs() )
        if( npc->getFateId() == 196 && npc->getBNpcBaseId() == 1631 && npc->getBNpcNameId() == 1858 )
          return npc;
      return nullptr;
    };
    centralSite.pEncounter->update( now + 6750 );
    if( spear() )
      return false;
    centralSite.pEncounter->update( now + 7000 );
    auto landed = spear();
    if( !landed || !challenger->hasStatusEffect( 13 ) || challenger->hasStatusEffect( 352 ) ||
        landed->getTriggerOwnerId() || landed->getHp() != 500 || landed->getMaxHp() != 500 )
    {
      Logger::error( "Steel Reign failed to land and bind at the selected point" );
      return false;
    }
    Entity::BNpcPtr gungnirs[ 3 ];
    int gungnirCount = 0;
    bool atCentre = false;
    bool atLeft = false;
    bool atRight = false;
    for( const auto& [ id, npc ] : territory.getBNpcs() )
    {
      if( npc->getFateId() != 196 || npc->getBNpcBaseId() != 1631 || npc->getBNpcNameId() != 1858 )
        continue;
      if( gungnirCount < 3 )
        gungnirs[ gungnirCount ] = npc;
      ++gungnirCount;
      const auto pos = npc->getPos();
      if( pos.x == centre.x && pos.z == centre.z )
        atCentre = true;
      else if( pos.x == leftPos.x && pos.z == leftPos.z )
        atLeft = true;
      else if( pos.x == rightPos.x && pos.z == rightPos.z )
        atRight = true;
    }
    if( gungnirCount != 3 || !atCentre || !atLeft || !atRight )
    {
      Logger::error( "Steel Reign failed to create one Gungnir at each challenger location" );
      return false;
    }
    NpcSpawnPacket gungnirSpawn( *landed, *challenger );
    if( gungnirSpawn.data().Mount.Id || gungnirSpawn.data().TriggerId || gungnirSpawn.data().FATE != 196 ||
        gungnirSpawn.data().PermissionInvisibility || ( gungnirSpawn.data().Flag & 8 ) ||
        !challenger->canInteractWithFate( *landed ) )
      return false;
    challenger->removeSingleStatusEffectById( 13 );
    odin->setHp( odin->getMaxHp() * 5 / 100 + 1 );
    centralSite.pEncounter->update( now + 7500 );
    if( odin->getCurrentAction() )
      return false;
    odin->setHp( ( odin->getMaxHp() * 5 + 99 ) / 100 );
    centralSite.pEncounter->update( now + 9250 );
    if( !challenger->hasStatusEffect( 352 ) || challenger->hasStatusEffect( 13 ) )
    {
      Logger::error( "Gungnir field failed to bleed or undid a cleansed bind" );
      return false;
    }
    for( auto& gungnir : gungnirs )
      gungnir->takeDamage( gungnir->getMaxHp(), false );
    centralSite.pEncounter->update( now + 9500 );
    if( spear() || centralSite.completed || challenger->hasStatusEffect( 352 ) )
    {
      Logger::error( "Spear death leaked effects or advanced Steel Reign" );
      return false;
    }
    Logger::info( "Gungnir throw, impact, cleanse, field and spear defeat passed" );
    auto finisher = odin->getCurrentAction();
    if( !finisher || finisher->getId() != 780 || finisher->getCastTime() != 30000 )
    {
      Logger::error( "Steel Reign failed to start the 30-second Zantetsuken at five percent" );
      return false;
    }
    finisher->interrupt();

    // Two distinct 64-bit parties share their low bits. Only the first has two contributors.
    auto ally = addChallenger( 0x10000128, centre );
    challenger->setPartyId( 0x100000001ULL );
    ally->setPartyId( 0x100000001ULL );
    leftChallenger->setPartyId( 0x200000001ULL );
    odin->hateListClear();
    for( const auto& member : { challenger, ally, leftChallenger, rightChallenger } )
      centralSite.participants[ member->getId() ].initialized = true;
    odin->hateListAdd( challenger, 55 );
    odin->hateListAdd( ally, 45 );
    odin->hateListAdd( leftChallenger, 25 );
    odin->hateListAdd( rightChallenger, 24 );
    centralSite.onDeath( *odin, now + 10000 );
    auto credit = [ & ]( const auto& member ) { return centralSite.participants.at( member->getId() ).credit; };
    if( credit( challenger ) != 100 || credit( ally ) != 100 ||
        credit( leftChallenger ) != 25 || credit( rightChallenger ) != 24 )
    {
      Logger::error( "Steel Reign contribution scores {}, {}, {}, {}", credit( challenger ), credit( ally ),
                     credit( leftChallenger ), credit( rightChallenger ) );
      return false;
    }
    std::vector< ItemPtr > prizeStacks;
    const bool goldPaid = checkPrize( centralSite, *challenger, credit( challenger ), 6164, 5, prizeStacks );
    const bool silverPaid = checkPrize( centralSite, *leftChallenger, credit( leftChallenger ), 6164, 1, prizeStacks );
    const bool bronzePaid = checkPrize( centralSite, *rightChallenger, credit( rightChallenger ), 6164, 0, prizeStacks );
    cleanupPrizeStacks( prizeStacks );
    if( !goldPaid || !silverPaid || !bronzePaid )
    {
      Logger::error( "Steel Reign rank payouts failed" );
      return false;
    }
    Logger::info( "Steel Reign party enmity and gold/silver/bronze inventory payouts passed" );
    ally->setFateId( 0 );
    territory.removeActor( ally );
    challenger->setFateId( 0 );
    territory.removeActor( challenger );
    leftChallenger->setFateId( 0 );
    territory.removeActor( leftChallenger );
    rightChallenger->setFateId( 0 );
    territory.removeActor( rightChallenger );
    pMgr->remove( centralSite );
    for( auto& [ id, fate ] : pMgr->m_fates )
      fate.nextStart = 0;
    pMgr->m_nextRoll = 0;
    Logger::info( "Steel Reign shared rotation cooldown passed" );

    // Isolate the normal opener and the 40% transition from the rest of the rotation.
    auto& odinRotation = centralSite.definition.actions.at( 887 );
    const auto savedRotation = odinRotation;
    odinRotation.erase( std::remove_if( odinRotation.begin(), odinRotation.end(), []( const auto& rule ) {
      return rule.rotation.front() != 778;
    } ), odinRotation.end() );
    if( odinRotation.size() != 1 )
      return false;
    odinRotation.front().initialDelayMs = 0;
    for( unsigned count = 1; count <= 4; ++count )
    {
      pMgr->activate( centralSite, now );
      if( !centralSite.pEncounter )
        return false;
      odin = centralSite.pEncounter->getBNpc( centralSite.config().trackHpLayout );
      std::vector< Entity::PlayerPtr > players;
      for( unsigned i = 0; i < count + 3; ++i )
      {
        auto pos = centre;
        pos.x += i == count + 1 ? 80.f : i >= count ? 12.f : count == 2 ? 0.f : 1.f * i;
        players.push_back( addChallenger( 0x10000130 + i, pos ) );
      }
      players[ count ]->setHp( 0 );
      players[ count + 2 ]->setFateId( 0 );
      odin->aggro( players.front() );
      const auto threshold = odin->getMaxHp() * 40 / 100;
      odin->setHp( threshold + 1 );
      const auto executeThrow = [ & ]() {
        auto cast = odin->getCurrentAction();
        if( !cast || cast->getId() != 778 )
          return false;
        cast->execute();
        odin->setCurrentAction( nullptr );
        return true;
      };
      centralSite.pEncounter->update( now + 1000 );
      if( !executeThrow() )
        return false;
      odin->setHp( threshold );
      centralSite.pEncounter->update( now + 3500 );
      if( odin->getCurrentAction() || spear() )
      {
        Logger::error( "Threshold replaced an in-flight Gungnir" );
        return false;
      }
      centralSite.pEncounter->update( now + 7000 );
      auto first = spear();
      if( !first || !executeThrow() )
      {
        Logger::error( "Lost Gungnir opener or deferred spread with {} participants", count );
        return false;
      }
      first->takeDamage( first->getMaxHp(), false );
      centralSite.pEncounter->update( now + 7500 );
      if( spear() )
        return false;
      centralSite.pEncounter->update( now + 13000 );
      std::vector< Entity::BNpcPtr > spread;
      std::set< float > positions;
      for( const auto& [ id, npc ] : territory.getBNpcs() )
      {
        if( npc->getFateId() != 196 || npc->getBNpcBaseId() != 1631 )
          continue;
        spread.push_back( npc );
        positions.insert( npc->getPos().x );
        if( std::none_of( players.begin(), players.begin() + count, [ & ]( const auto& p ) {
              return npc->getPos().x == p->getPos().x;
            } ) )
          return false;
      }
      if( spread.size() != std::min( count, 3u ) || positions.size() != ( count == 2 ? 1 : spread.size() ) ||
          players[ count ]->hasStatusEffect( 13 ) || players[ count + 2 ]->hasStatusEffect( 13 ) )
      {
        Logger::error( "Gungnir selected {} spears at {} positions for {} eligible players", spread.size(), positions.size(), count );
        return false;
      }
      players.front()->removeSingleStatusEffectById( 13 );
      centralSite.pEncounter->update( now + 15500 );
      uint64_t tick = now + 15500;
      for( auto& point : spread )
      {
        point->takeDamage( point->getMaxHp(), false );
        centralSite.pEncounter->update( tick += 500 );
        if( players.front()->hasStatusEffect( 352 ) != bool( spear() ) || players.front()->hasStatusEffect( 13 ) )
          return false;
      }
      Logger::info( "Gungnir transition with {} eligible, three excluded, {} spears at {} positions passed", count, spread.size(), positions.size() );
      for( auto& player : players )
      {
        player->setFateId( 0 );
        territory.removeActor( player );
      }
      pMgr->remove( centralSite );
    }
    odinRotation = savedRotation;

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
    {
      Logger::error( "No independent visitor spawned for the level sync test" );
      return false;
    }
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
    {
      Logger::error( "Visitor FATE {} level {} expected {}, target {}, observer {}, enrolled {}",
                     passer->getFateId(), passer->getEffectiveLevel(), boss.config().syncLevel,
                     passer->canResolveAction( *sprite ), pPlayer->getFateId(), boss.participants.count( passer->getId() ) );
      return false;
    }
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
      eventMgr.eventStart( *pPlayer, pNode->getId(), Common::FATE_DIRECTOR_ID, Event::EventHandler::Talk, 0, 0 );
      pMgr->onTalk( *pPlayer, pNode->getId() );
      eventMgr.checkEvent( *pPlayer, Common::FATE_DIRECTOR_ID );
      auto pAction = pPlayer->getCurrentAction();
      auto pickup = pPlayer->getEvent( Common::FATE_DIRECTOR_ID );
      if( !pickup || !pickup->isEventAction() || pickup->getActorId() != pNode->getId() ||
          !pAction || pAction->getId() != 6 || pAction->getCastTime() != 2000 )
      {
        Logger::error( "Collection FATE {} smoke test failed at line {}", id, __LINE__ );
        return false;
      }
      pAction->execute();
      pPlayer->setCurrentAction( nullptr );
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
        if( !pNpc || pNpc->getFateId() != 120 || pNpc->getBNpcType() != Common::BNpcType::Enemy ||
            pNpc->getBNpcNameId() != 120 || pNpc->getBNpcBaseId() != 142 || pNpc->getAutoAttackId() != 870 ||
            !pNpc->isAlive() )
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
