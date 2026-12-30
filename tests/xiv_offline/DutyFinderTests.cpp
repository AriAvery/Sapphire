#include "TestSuites.h"
#include <Script/ScriptMgr.h>
#include <Territory/InstanceObjectCache.h>
#include <fstream>
#include <Inventory/Item.h>

#include <Exd/ExdData.h>
#include <Logging/Logger.h>
#include <Service.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include "Actor/Player.h"
#include "ContentFinder/ContentFinder.h"
#include "Manager/PartyMgr.h"
#include "Manager/EventMgr.h"
#include "Manager/PlayerMgr.h"
#include "Manager/TaskMgr.h"
#include "Manager/TerritoryMgr.h"
#include "Manager/WarpMgr.h"
#include "Network/GameConnection.h"
#include "Network/Hive.h"
#include "Network/PacketWrappers/WarpPacket.h"
#include "Network/PacketWrappers/EventOrderPacket.h"
#include "Network/PacketWrappers/PartyPosPacket.h"
#include "Actor/EventObject.h"
#include "Actor/BNpc.h"
#include "Encounter/Encounter.h"
#include "Territory/InstanceContent.h"
#include "xiv_offline/OfflineDuty.h"
#include "xiv_offline/OfflineParty.h"
#include "xiv_offline/OfflinePartyInternal.h"
#include "CompanyChecks.h"

using namespace Sapphire;
using namespace Sapphire::World;

namespace
{
  bool checkCapturedPackets()
  {
    using namespace Network::Packets::WorldPackets::Server;
    static_assert( sizeof( FFXIVIpcMoveTerritory ) == 64 && offsetof( FFXIVIpcMoveTerritory, zoneId ) == 4 );
    static_assert( sizeof( FFXIVIpcPartyPos ) == 64 );
    auto& exd = Common::Service< Data::ExdData >::ref();
    auto ready = eventOrderReply( exd, 1, 161, 3, 0x110001, 0x80000000 );
    auto node = eventOrderReply( exd, 1, 148, 0, 0x375c8, 0 );
    auto rare = eventOrderReply( exd, 1, 398, 0, 0x30000 | 31442, 0 );
    if( !ready || ready->data().param1 != 0x110001 || ready->data().param2 != 0x80000000 ||
        ready->data().param3 != 1 || !node || node->data().param4 != 6 || !rare || rare->data().param4 != 4 ||
        eventOrderReply( exd, 1, 148, 0, 0x30000 | 31442, 0 ) ||
        eventOrderReply( exd, 1, 148, 0, 0x110001, 0x80000000 ) ||
        eventOrderReply( exd, 1, 161, 3, 0x80030003, 0x40000001 ) ||
        !eventOrderReply( exd, 1, 192, 10004, 0x180001, 0 ) )
    {
      Logger::error( "Duty or gathering event order did not match capture" );
      return false;
    }
    auto entry = makeWarpStart( 1, Common::WARP_TYPE_INSTANCE_CONTENT, 161 );
    auto exit = makeWarpStart( 1, Common::WARP_TYPE_CONTENT_END_RETURN, 148 );
    auto clear = makeWarpStart( 1, Common::WARP_TYPE_CONTENT_END_RETURN, 400, true );
    auto teleport = makeWarpStart( 1, Common::WARP_TYPE_TELEPO, 129 );
    const auto departure = makeAethernetDeparture( 0x10000009 );
    if( departure->getSourceActor() != 0x10000009 || departure->getTargetActor() != 0x10000009 ||
        departure->data().category != Network::ActorControl::Appear ||
        departure->data().param1 != 3 || departure->data().param2 )
    {
      Logger::error( "Aethernet departure must flash on the traveler before the fade" );
      return false;
    }
    const auto town = []( uint16_t destination )
    {
      auto warp = makeWarpStart( 1, Common::WARP_TYPE_TOWN_TRANSLATE, destination );
      return warp->data().param1 == 14 &&
             warp->data().param2 == 4 && !warp->data().param3 &&
             warp->data().param4 == destination && warp->data().param5 == 1;
    };
    if( tagQuestExit( 56, 153, true ) || !tagQuestExit( 17, 153, true ) || tagQuestExit( 76, 148, false ) ||
        !tagQuestExit( 76, 148, true ) || entry->data().param1 != 11 || entry->data().param2 != 1 || entry->data().param3 != 1 ||
        entry->data().param4 != 161 || entry->data().param5 != 1 || exit->data().param1 != 12 ||
        exit->data().param3 != 1 || exit->data().param4 || clear->data().param4 != 0x8190 ||
        teleport->data().param2 != 1 || teleport->data().param3 || !town( 130 ) || !town( 131 ) ||
        arrivalAnimation( Common::WARP_TYPE_INSTANCE_CONTENT ) || arrivalAnimation( Common::WARP_TYPE_TOWN_TRANSLATE ) != 3 )
      return false;

    auto owner = Entity::make_Player(), member = Entity::make_Player();
    owner->setConnected( true );
    member->setConnected( true );
    owner->setTerritoryId( 101 );
    member->setTerritoryId( 102 );
    member->Chara::setPos( { 12.f, -3.f, 44.f }, false );
    auto hidden = makePartyPos( *owner, { owner, member } );
    member->setTerritoryId( 101 );
    auto visible = makePartyPos( *owner, { owner, member } );
    const auto& slot = visible->data().Member[ 1 ];
    if( !hidden->data().Member[ 0 ].Valid || hidden->data().Member[ 1 ].Valid || !slot.Valid ||
        slot.Pos[ 0 ] != Common::Util::floatToUInt16( 12.f ) || slot.Pos[ 1 ] != Common::Util::floatToUInt16( -3.f ) ||
        slot.Pos[ 2 ] != Common::Util::floatToUInt16( 44.f ) || visible->data().Member[ 2 ].Valid )
      return false;
    Logger::info( "Captured gathering orders, duty transfers and party position slots passed" );
    return true;
  }

  void move()
  {
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    const auto now = Common::Util::getTimeMs();
    tasks.update( now );
    tasks.update( now + 1100 );
  }

  bool checkTeleportFare()
  {
    auto player = Entity::make_Player();
    auto& warps = Common::Service< Manager::WarpMgr >::ref();
    auto& territories = Common::Service< Manager::TerritoryMgr >::ref();
    auto zone = territories.getTerritoryByTypeId( 129 );
    auto uldah = territories.getTerritoryByTypeId( 130 );
    if( !zone || !uldah || !territories.getTerritoryByTypeId( 131 ) )
      return false;
    player->initInventory();
    player->setId( 0x10000009 );
    player->setConnected( true );
    player->setHp( 100 );
    player->setTerritoryTypeId( 129 );
    player->setTerritoryId( zone->getGuId() );
    auto wallet = make_Item( 1, 1 );
    wallet->setStackSize( 999 );
    player->updateContainer( Common::Currency, 0, wallet );

    player->teleportQuery( 8, false );
    if( player->getTeleportQuery().targetAetheryte != 8 )
      return false;
    player->teleportQuery( UINT16_MAX, false );
    if( warps.executeTeleportQuery( *player ) || wallet->getStackSize() != 999 )
      return false;
    player->teleportQuery( 8, true );
    if( warps.executeTeleportQuery( *player ) || player->getTeleportQuery().targetAetheryte )
      return false;
    player->teleportQuery( 2, false );
    wallet->setStackSize( 1 );
    if( warps.executeTeleportQuery( *player ) || wallet->getStackSize() != 1 || player->getTeleportQuery().targetAetheryte )
      return false;
    wallet->setStackSize( 999 );
    player->teleportQuery( 8, false );
    const auto price = player->getTeleportQuery().cost;
    if( !price || !warps.executeTeleportQuery( *player ) || warps.executeTeleportQuery( *player ) ||
        wallet->getStackSize() != 999u - price )
      return false;
    move();
    if( !warps.acknowledgeWarp( *player ) || !warps.finishWarp( *player ) )
      return false;
    // Aethernet starts the departure timeline, then the fade, then the move.
    const auto balance = wallet->getStackSize();
    warps.requestPlayerTeleport( *player, 8, 2 );
    move();
    if( warps.acknowledgeWarp( *player ) )
      return false;
    move();
    if( !warps.acknowledgeWarp( *player ) || !warps.finishWarp( *player ) || wallet->getStackSize() != balance )
      return false;
    player->Chara::setPos( { 1.f, 2.f, 3.f }, false );
    warps.requestPlayerTeleport( *player, 8, 2 );
    warps.cancelWarp( *player );
    move();
    move();
    if( warps.acknowledgeWarp( *player ) || player->getPos().x != 1.f )
      return false;

    // Travel from the Adventurers' Guild to the Thaumaturges' Guild in the Steps of Nald.
    player->setTerritoryTypeId( 130 );
    player->setTerritoryId( uldah->getGuId() );
    player->Chara::setPos( { 65.85f, 4.f, -117.95f }, false );
    warps.requestPlayerTeleport( *player, 34, 2 );
    move();
    if( warps.acknowledgeWarp( *player ) )
      return false;
    move();
    const auto shardX = player->getPos().x;
    if( shardX < -156.f || shardX > -155.f || !warps.acknowledgeWarp( *player ) ||
        !warps.finishWarp( *player ) || wallet->getStackSize() != balance )
      return false;

    // Cancel a trip to the Gladiators' Guild in the Steps of Thal before the zone changes.
    player->Chara::setPos( { 4.f, 5.f, 6.f }, false );
    player->teleportQuery( 9, false );
    if( player->getTeleportQuery().targetAetheryte != 9 )
      return false;
    warps.requestPlayerTeleport( *player, 35, 2 );
    if( player->getTeleportQuery().targetAetheryte ) // Only a valid transfer clears the quote.
      return false;
    warps.cancelWarp( *player );
    move();
    move();
    const auto pos = player->getPos();
    if( warps.acknowledgeWarp( *player ) || player->getTerritoryTypeId() != 130 ||
        player->getTerritoryId() != uldah->getGuId() || wallet->getStackSize() != balance ||
        pos.x != 4.f || pos.y != 5.f || pos.z != 6.f )
      return false;
    Logger::info( "Aethernet departure, free travel and cancellation passed in Limsa and Ul'dah" );
    Logger::info( "Teleport replacement, missing ticket, changed balance and single payment passed" );
    return true;
  }

  bool checkHousingTravel()
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto& warps = Common::Service< Manager::WarpMgr >::ref();
    auto& territories = Common::Service< Manager::TerritoryMgr >::ref();
    auto& objects = Common::Service< InstanceObjectCache >::ref();
    auto player = Entity::make_Player();
    player->initInventory();
    player->setId( 0x10000009 );
    player->setClassJob( Common::ClassJob::Gladiator );
    player->setLevel( 50 );
    player->setConnected( true );
    player->setIsLogin( false );
    player->setLoadingComplete( true );
    player->setHp( 100 );
    auto wallet = make_Item( 1, 1 );
    wallet->setStackSize( 999 );
    player->updateContainer( Common::Currency, 0, wallet );

    auto enter = [&]( uint32_t district ) {
      auto zone = territories.getTerritoryByGuId( ( district << 16 ) | 5u );
      if( !zone || zone->getTerritoryTypeId() != district )
        return false;
      player->setTerritoryTypeId( district );
      player->setTerritoryId( zone->getGuId() );
      return true;
    };
    auto talk = [&]( uint32_t actor, uint32_t handler, uint16_t scene ) {
      events.eventStart( *player, actor, handler, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *player, actor, handler ) )
        return false;
      events.checkEvent( *player, handler );
      auto event = player->getEvent( handler );
      return event && event->acceptsReturn( scene );
    };
    auto fail = []( int line ) {
      Logger::error( "Housing travel failed at line {}", line );
      return false;
    };
    constexpr uint32_t goblet = 66749;
    constexpr uint32_t recruit = 4575558;
    auto speak = [&]( uint16_t scene ) {
      if( !talk( recruit, goblet, scene ) )
        return false;
      events.handleReturnEventScene( *player, goblet, scene, 0, 1, { 0 } );
      return !player->getEventCount() && !player->isOccupiedByEvent();
    };
    if( !enter( 341 ) || !speak( 7 ) || player->hasQuest( goblet ) )
      return fail( __LINE__ );
    auto& quest = player->getQuestByIndex( 0 );
    quest = World::Quest( static_cast< uint16_t >( goblet ), 1, 0 );
    if( !speak( 7 ) || quest.getSeq() != 1 )
      return fail( __LINE__ );
    auto thanalan = territories.getTerritoryByTypeId( 140 );
    if( !thanalan )
      return fail( __LINE__ );
    player->setTerritoryTypeId( 140 );
    player->setTerritoryId( thanalan->getGuId() );
    if( !talk( 4505908, goblet, 2 ) )
      return fail( __LINE__ );
    events.handleReturnEventScene( *player, goblet, 2, 0, 1, { 0 } );
    if( quest.getSeq() != 2 || !talk( 4505908, goblet, 4 ) )
      return fail( __LINE__ );
    events.handleReturnEventScene( *player, goblet, 4, 0, 1, { 0 } );
    if( quest.getSeq() != 2 || !enter( 341 ) )
      return fail( __LINE__ );
    events.eventStart( *player, player->getId(), goblet, Event::EventHandler::EnterTerritory, 0, 341 );
    scripts.onEnterTerritory( *player, goblet, 0, 0 );
    auto arrival = player->getEvent( goblet );
    if( !arrival || !arrival->acceptsReturn( 3 ) || quest.getSeq() != 2 )
      return fail( __LINE__ );
    events.handleReturnEventScene( *player, goblet, 3, 0, 1, { 0 } );
    if( quest.getSeq() != 3 || !speak( 5 ) || quest.getSeq() != 255 ||
        !speak( 7 ) || quest.getSeq() != 255 || player->isQuestCompleted( goblet ) )
      return fail( __LINE__ );
    quest.setSeq( 2 );
    if( !talk( recruit, goblet, 5 ) || quest.getSeq() != 3 )
      return fail( __LINE__ );
    events.handleReturnEventScene( *player, goblet, 5, 1, 0, {} );
    if( quest.getSeq() != 3 || !speak( 5 ) || quest.getSeq() != 255 )
      return fail( __LINE__ );
    quest = World::Quest( 0, 0, 0 );
    player->updateQuestsCompleted( goblet );
    if( !speak( 7 ) || player->hasQuest( goblet ) || !player->isQuestCompleted( goblet ) )
      return fail( __LINE__ );

    auto choose = [&]( const std::vector< uint32_t >& result, uint8_t error, bool stale = false ) {
      const auto district = player->getTerritoryTypeId();
      const uint32_t shard = district == 339 ? 0x001E0001 : district == 340 ? 0x001E0006 : 0x001E000B;
      const uint32_t actor = district == 339 ? 4573391 : district == 340 ? 4573433 : 4573498;
      if( !talk( actor, shard, 0 ) )
        return false;
      if( stale )
        player->setTerritoryId( player->getTerritoryId() + 1 );
      events.handleReturnEventScene( *player, shard, 0, error, static_cast< uint8_t >( result.size() ), result );
      return !player->getEventCount() && !player->isOccupiedByEvent();
    };
    auto reject = [&]( const std::vector< uint32_t >& result, uint8_t error = 0, bool stale = false ) {
      const auto pos = player->getPos();
      if( !choose( result, error, stale ) )
        return false;
      move();
      move();
      return !warps.acknowledgeWarp( *player ) && Common::Util::distance( player->getPos(), pos ) < 0.01f;
    };
    if( !reject( {} ) || !reject( { 0 } ) || !reject( { 0, 12 } ) || !reject( { 1, 12 }, 1 ) ||
        !reject( { 1 } ) || !reject( { 43 } ) || !reject( { UINT32_MAX } ) || !reject( { 12 }, 0, true ) )
      return fail( __LINE__ );

    // Aethernet EXD order, including both halves of all three districts.
    const uint32_t landings[] = {
      4573387, 4573396, 4573404, 4573408, 4573416, 4573435, 4573443,
      4573451, 4573456, 4573473, 4573499, 4573636, 4573640, 4573647,
      4573656, 4656718, 4656721, 4660260, 4660263, 4656726, 4656730,
      5347562, 5347565, 5347567, 5347569, 5347571, 5347573, 5347575,
      5362858, 5362859, 5362861, 5362863, 5362865, 5362867, 5362869,
      5364262, 5364264, 5364266, 5364268, 5364270, 5364272, 5364274
    };
    for( uint32_t index = 1; index <= std::size( landings ); ++index )
    {
      auto landing = objects.getPopRangeInfo( landings[ index - 1 ] );
      if( !landing || !enter( landing->m_territoryTypeId ) )
        return fail( __LINE__ );
      const auto ward = player->getTerritoryId();
      const auto pos = player->getPos();
      player->setLoadingComplete( true );
      if( !( index % 2 ? choose( { index }, 0 ) : choose( { 1, index }, 0 ) ) )
        return fail( __LINE__ );
      move();
      if( warps.acknowledgeWarp( *player ) || Common::Util::distance( player->getPos(), pos ) > 0.01f )
        return fail( __LINE__ );
      move();
      if( !warps.acknowledgeWarp( *player ) || !warps.finishWarp( *player ) ||
          player->getTerritoryId() != ward || player->getTerritoryTypeId() != landing->m_territoryTypeId ||
          Common::Util::distance( player->getPos(), landing->m_pos ) > 0.01f || wallet->getStackSize() != 999 )
        return fail( __LINE__ );
    }
    Logger::info( "Goblet recruit scenes, 42 housing landings, ward retention, free travel and cancellation passed" );
    return true;
  }

  bool checkProgress()
  {
    auto pPlayer = Entity::make_Player();
    auto& progress = pPlayer->getDutyProgress();
    struct Entry {
      uint16_t quest;
      uint16_t territory;
      uint16_t condition;
      uint16_t content;
      uint8_t seq;
      uint8_t next;
      uint16_t destination{ 0 };
    };
    const Entry entries[] = {
      { 675, 157, 4, 4, 3, 255 }, { 677, 164, 2, 2, 2, 255 }, { 660, 161, 3, 3, 3, 4 }, { 343, 202, 56, 20001, 4, 5 },
      { 514, 169, 1, 1, 2, 3, 153 }, { 801, 166, 6, 6, 2, 3, 148 }, { 832, 158, 8, 8, 3, 4 }, { 857, 206, 57, 20002, 2, 255, 139 }
    };
    auto& exd = Common::Service< Data::ExdData >::ref();
    for( const auto& entry : entries )
    {
      auto pType = exd.getRow< Excel::TerritoryType >( entry.territory );
      auto pCondition = exd.getRow< Excel::ContentFinderCondition >( entry.condition );
      if( !pType || !pCondition || pType->data().ContentFinderConditionId != entry.condition || pCondition->data().InstanceContentId != entry.content )
      {
        Logger::error( "Duty lookup for {} gave condition {}", entry.territory, pType ? pType->data().ContentFinderConditionId : 0 );
        return false;
      }
      auto& quest = pPlayer->getQuestByIndex( 0 );
      quest = Quest( entry.quest, entry.seq - 1, 0 );
      progress.restore( *pPlayer );
      if( progress.isUnlocked( entry.content ) || progress.complete( *pPlayer, entry.content ) )
        return false;
      quest.setSeq( entry.seq );
      pPlayer->updateQuest( quest );
      if( !progress.isUnlocked( entry.content ) || progress.isCleared( entry.content ) ||
          !progress.complete( *pPlayer, entry.content ) || quest.getSeq() != entry.next ||
          progress.complete( *pPlayer, entry.content ) ||
          ( entry.destination && pPlayer->getPrevTerritoryTypeId() != entry.destination ) )
        return false;
    }

    DutyProgress restored;
    pPlayer->getQuestByIndex( 0 ) = Quest( 675, 3, 0 );
    restored.restore( *pPlayer );
    if( !restored.isUnlocked( 4 ) || restored.isCleared( 4 ) )
      return false;
    pPlayer->getQuestByIndex( 0 ) = Quest( 675, 255, 0 );
    restored.restore( *pPlayer );
    if( !restored.isCleared( 4 ) )
      return false;

    DutyProgress loaded;
    loaded.load( { progress.unlocks().begin(), progress.unlocks().end() }, { progress.clears().begin(), progress.clears().end() } );
    for( const auto& entry : entries )
      if( !loaded.isUnlocked( entry.content ) || !loaded.isCleared( entry.content ) )
        return false;
    if( loaded.unlocks()[ 28 ] != 175 || loaded.clears()[ 56 ] != 3 || loaded.isUnlocked( 5 ) ||
        loaded.isUnlocked( 0 ) || loaded.isCleared( 20043 ) || loaded.isUnlocked( 47 ) )
      return false;
    for( uint32_t quest : { 65594u, 65595u, 65596u } )
    {
      auto adventurer = Entity::make_Player();
      adventurer->updateQuestsCompleted( quest );
      auto& hests = adventurer->getDutyProgress();
      hests.restore( *adventurer );
      if( !hests.isUnlocked( 10001 ) || hests.isCleared( 10001 ) || hests.isUnlocked( 10002 ) )
        return false;
    }
    if( !progress.unlock( *pPlayer, 10001 ) || progress.complete( *pPlayer, 10002 ) )
      return false;
    for( uint32_t id = 10001; id <= 10014; ++id )
    {
      if( !progress.isUnlocked( id ) || progress.isUnlocked( id + 1 ) || !progress.complete( *pPlayer, id ) ||
          progress.complete( *pPlayer, id ) || progress.isUnlocked( id + 1 ) != ( id < 10014 ) )
        return false;
    }
    // An older save can have a clear flag with no subsequent unlock.
    auto oldClears = progress.clears();
    oldClears[ 47 ] = 3;
    loaded.load( {}, { oldClears.begin(), oldClears.end() } );
    loaded.restore( *pPlayer );
    if( !loaded.isUnlocked( 10011 ) || loaded.isUnlocked( 10012 ) )
      return false;
    oldClears[ 47 ] = 0;
    loaded.load( {}, { oldClears.begin(), oldClears.end() } );
    loaded.restore( *pPlayer );
    if( !loaded.isUnlocked( 10009 ) || loaded.isUnlocked( 10010 ) )
      return false;
    oldClears[ 46 ] = 1;
    loaded.load( {}, { oldClears.begin(), oldClears.end() } );
    loaded.restore( *pPlayer );
    if( !loaded.isUnlocked( 10002 ) || loaded.isUnlocked( 10003 ) || loaded.isCleared( 10002 ) )
      return false;
    oldClears[ 46 ] = 0x3f; // Save from before the level 25 routes were available.
    loaded.load( {}, { oldClears.begin(), oldClears.end() } );
    loaded.restore( *pPlayer );
    if( !loaded.isUnlocked( 10007 ) || loaded.isCleared( 10007 ) || loaded.isUnlocked( 10008 ) )
      return false;
    Logger::info( "Duty territory links, guildhest progression, completion and save flags passed" );
    return true;
  }
}// namespace

bool Tests::testTravel()
{
  return checkCapturedPackets() && checkTeleportFare() && checkHousingTravel();
}

bool Tests::testDutyFinder( Entity::Player& player )
{
  using namespace OfflinePartyDetail;
  if( !testTravel() || !checkProgress() )
    return false;

  auto& mgr = Common::Service< Manager::TerritoryMgr >::ref();
  auto& parties = Common::Service< Manager::PartyMgr >::ref();
  auto& finder = Common::Service< World::ContentFinder >::ref();
  auto pStart = mgr.getTerritoryByGuId( player.getTerritoryId() );
  auto& warps = Common::Service< Manager::WarpMgr >::ref();
  const auto finishTransfer = [ & ] {
    if( !player.hasCondition( Common::PlayerCondition::BetweenAreas ) || warps.acknowledgeWarp( player ) ||
        !warps.finishWarp( player ) || player.hasCondition( Common::PlayerCondition::BetweenAreas ) )
      return false;
    player.setLoadingComplete( true );
    player.setIsLogin( false );
    return !warps.finishWarp( player );
  };
  auto& progress = player.getDutyProgress();
  finder.accept( player );
  finder.withdraw( player );
  finder.registerContentRequest( player, 157, 1 );
  if( finder.isQueued( player ) )
    return false;
  progress.unlock( player, 4 );
  progress.unlock( player, 20001 );
  finder.registerContentRequest( player, 157, 0 );
  if( finder.isQueued( player ) )
    return false;
  finder.registerContentRequest( player, 157, 1 );
  if( !player.hasCondition( Common::PlayerCondition::WaitingForDutyFinder ) )
    return false;
  finder.update();
  if( !finder.isQueued( player ) || player.hasCondition( Common::PlayerCondition::WaitingForDutyFinder ) ||
      player.hasCondition( Common::PlayerCondition::WaitingForDuty ) )
    return false;
  finder.withdraw( player );
  finder.accept( player );
  if( finder.isQueued( player ) || player.hasCondition( Common::PlayerCondition::WaitingForDuty ) )
    return false;

  // Guests are selected for solo matchmaking, but never summoned by queueing or cancelling.
  OfflineParty::update( player, Common::Util::getTimeMs() );
  if( !OfflineParty::handleCommand( player, "!vparty match" ) )
    return false;
  auto& matching = rosters.at( player.getCharacterId() );
  const auto original = OfflineRoster::write( matching.lineup );
  finder.registerContentRequest( player, 157, 0 );
  finder.update();
  if( !finder.isQueued( player ) || player.getPartyId() )
    return false;
  finder.withdraw( player );
  if( player.getPartyId() || matching.guestsActive || original != OfflineRoster::write( matching.lineup ) )
    return false;
  DutyParty visitors;
  if( !OfflineDuty::selectParty( player, 4, false, visitors ).empty() || visitors.size() != 4 ||
      visitors.slots != 7 || !OfflineParty::beginDuty( player, visitors.slots ) || !matching.guestsActive || !player.getPartyId() )
    return false;
  OfflineParty::resetDuty( player );
  for( size_t i = 0; i < 3; ++i )
  {
    auto& guest = matching.companions[ i ];
    if( !guest.pActor || guest.pActor->getName() != matching.lineup[ i ].name )
      return false;
    const auto territory = guest.pActor->getTerritoryId();
    const auto visible = guest.visible;
    guest.pActor->setTerritoryId( player.getTerritoryId() );
    guest.visible = true;
    const bool valid = Tests::validateCompanyProfile( player, guest.pActor, matching.guests.identities[ i ] );
    guest.visible = visible;
    guest.pActor->setTerritoryId( territory );
    if( !valid )
      return false;
  }
  OfflineParty::endDuty( player );
  if( player.getPartyId() || matching.guestsActive || matching.matchRequested || original != OfflineRoster::write( matching.lineup ) )
    return false;
  Logger::info( "Visitor matching, withdrawal, guest party, wipe and saved lineup restoration passed" );

  // A repeat clear should advance a reaccepted quest without granting another first-clear bonus.
  progress.unlock( player, 2 );
  if( !progress.complete( player, 2 ) )
    return false;
  auto& quest = player.getQuestByIndex( 0 );
  quest = Quest( 677, 2, 0 );
  finder.registerContentRequest( player, 164, 1 );
  finder.update();
  finder.accept( player );
  finder.update();
  move();
  auto pSoloZone = mgr.getTerritoryByGuId( player.getTerritoryId() );
  auto pSolo = pSoloZone ? pSoloZone->getAsInstanceContent() : nullptr;
  if( !pSolo || pSolo->getInstanceContentId() != 2 || player.getPartyId() ||
      !player.hasCondition( Common::PlayerCondition::BoundByDuty48 ) )
    return false;
  if( !finishTransfer() )
    return false;
  pSolo->setExpireValue( 123 );
  pSolo->setState( InstanceContentState::DutyFinished );
  pSolo->updateState( Common::Util::getTimeMs() );
  if( quest.getSeq() != 255 || pSolo->getExpireValue() < 599 || pSolo->getExpireValue() > 600 )
    return false;
  quest.setSeq( 2 );
  pSolo->setExpireValue( 45 );
  pSolo->sendDutyComplete();
  if( quest.getSeq() != 2 || pSolo->getExpireValue() > 45 )
    return false;
  quest = Quest();
  pSolo->setExpireValue( 0 );
  pSolo->updateState( Common::Util::getTimeMs() );
  move();
  if( !pSolo->isTerminationReady() || player.getTerritoryId() != pStart->getGuId() ||
      player.hasCondition( Common::PlayerCondition::BoundByDuty48 ) )
    return false;
  mgr.removeTerritoryInstance( pSolo->getGuId() );
  if( !finishTransfer() )
    return false;
  OfflineParty::logout( player );
  Logger::info( "Solo transfer and one-time quest credit for a repeat clear passed" );

  const auto path = partyFolder + std::to_string( player.getCharacterId() );
  Common::OfflineRoster::Lineup team{};
  for( size_t i = 0; i < team.size(); ++i )
  {
    const auto job = Common::OfflineRoster::starters[ i + 1 ];
    team[ i ] = { job, 1, true, Common::OfflineRoster::suggestions[ i ] };
  }
  persist( path + ".party", Common::OfflineRoster::write( team ) );
  OfflineParty::update( player, 1000 );
  if( player.getPartyId() || !OfflineParty::handleCommand( player, "!vparty call" ) )
    return false;
  OfflineParty::update( player, 1100 );
  auto pParty = parties.getParty( player.getPartyId() );
  DutyParty party;
  if( !pParty || pParty->PartyCount != 8 || !OfflineDuty::selectParty( player, 4, false, party ).empty() ||
      party.size() != 4 || party.tanks != 1 || party.damage != 2 || party.healers != 1 )
    return false;
  // The owner tanks. Prefer the conjurer, thaumaturge and arcanist over earlier damage slots.
  const Common::OfflineRoster::Parties preferred{ 0x70, 0x7f };
  persist( path + ".parties", preferred.write() );
  if( !OfflineDuty::selectParty( player, 4, false, party ).empty() || party.slots != preferred.light )
    return false;
  persist( path + ".parties", "0 0" );
  Logger::info( "Duty eligibility, undersized registration, withdrawal and preferred party composition passed" );

  finder.registerContentRequest( player, 202, 0 );
  finder.update();
  OfflineParty::handleCommand( player, "!vparty dismiss 5" );
  finder.accept( player );
  finder.update();
  if( finder.isQueued( player ) || player.hasCondition( Common::PlayerCondition::BetweenAreas ) )
    return false;
  OfflineParty::handleCommand( player, "!vparty call 5" );
  finder.registerContentsRequest( player, { 0, 161, 157 } );
  finder.update();
  if( !finder.isQueued( player ) || player.hasCondition( Common::PlayerCondition::WaitingForDutyFinder ) ||
      player.hasCondition( Common::PlayerCondition::WaitingForDuty ) )
    return false;
  finder.accept( player );
  if( !player.hasCondition( Common::PlayerCondition::WaitingForDuty ) )
    return false;
  finder.accept( player );
  finder.update();
  if( finder.isQueued( player ) || player.hasCondition( Common::PlayerCondition::WaitingForDuty ) ||
      !player.hasCondition( Common::PlayerCondition::BetweenAreas ) || pParty->PartyCount != 4 )
    return false;
  OfflineParty::handleCommand( player, "!vparty call" );
  if( pParty->PartyCount != 4 )
    return false;
  Logger::info( "Duty confirmation, stale invitation and party reservation passed" );

  move();
  auto pZone = mgr.getTerritoryByGuId( player.getTerritoryId() );
  auto pInstance = pZone ? pZone->getAsInstanceContent() : nullptr;
  if( !pInstance || pInstance->getInstanceContentId() != 4 || !pInstance->isPlayerBound( player.getId() ) ||
      pInstance->bindPlayer( player.getId() + 1 ) || player.getEffectiveLevel() != 18 ||
      !player.hasCondition( Common::PlayerCondition::BoundByDuty ) ||
      !player.hasCondition( Common::PlayerCondition::BoundByDuty48 ) )
    return false;
  if( !finishTransfer() )
    return false;
  OfflineParty::update( player, 2000 );
  for( const auto id : pParty->MemberId )
  {
    if( !id )
      continue;
    auto member = Common::Service< Manager::PlayerMgr >::ref().getPlayer( id );
    if( !member || member->getTerritoryId() != pInstance->getGuId() || member->getEffectiveLevel() != 18 || !member->hasCondition( Common::PlayerCondition::BoundByDuty ) )
      return false;
  }
  Logger::info( "Duty transfer and level sync passed" );
  const auto circle = pInstance->getStartCircle();
  if( !circle || !circle->contains( player.getPos() ) ||
      Common::Util::distance( player.getPos(), { 359.516f, 45.9202f, -225.417f } ) > 0.02f )
    return false;
  auto moveInsideDuty = [&]( Common::Vector3 point ) {
    using namespace Network::Packets;
    Network::GameConnection connection( std::make_shared< Network::Hive >(), nullptr );
    FFXIVARR_PACKET_RAW packet{};
    const auto header = sizeof( FFXIVARR_IPC_HEADER );
    packet.data.resize( header + 40 );
    packet.data[ 2 ] = 0x78;
    packet.data[ 3 ] = 0x02;
    std::memcpy( packet.data.data() + header + 16, &point, sizeof( point ) );
    connection.moveHandler( packet, player );
    return Common::Util::distance( point, player.getPos() ) < 0.01f;
  };
  const auto outside = circle->center + Common::Vector3{ 4.f, 0.f, 0.f };
  if( !moveInsideDuty( circle->center + Common::Vector3{ 1.f, 0.f, 0.f } ) ||
      moveInsideDuty( outside ) || !circle->contains( player.getPos() ) )
    return false;
  auto& roster = rosters.at( player.getCharacterId() );
  const auto admitted = roster.dutySlots;
  unsigned savedLevel = 0;
  if( !( std::ifstream( path + ".level" ) >> savedLevel ) || savedLevel != player.getEffectiveLevel() )
    return false;
  size_t reserve = 0;
  while( reserve < team.size() && !( admitted & ( 1u << reserve ) ) )
    ++reserve;
  if( reserve == team.size() )
    return false;
  // Launcher edits made during a duty must wait until exit, even across a wipe.
  team[ reserve ].active = false;
  persist( path + ".party", Common::OfflineRoster::write( team ) );
  auto checkFormation = [&]() {
    size_t present = 0;
    for( size_t i = 0; i < roster.companions.size(); ++i )
    {
      auto& slot = roster.companions[ i ];
      auto member = slot.pActor;
      if( !( admitted & ( 1u << i ) ) )
      {
        if( member )
          return false;
        continue;
      }
      if( !member || !member->isAlive() || !slot.visible || !player.hasSpawnedActor( member->getId() ) ||
          !member->getInRangePlayerIds().count( player.getCharacterId() ) ||
          !member->hasCondition( Common::PlayerCondition::BoundByDuty ) ||
          member->getBoundEncounterId() || !circle->contains( member->getPos() ) )
        return false;
      ++present;
    }
    return present == 3;
  };
  if( !checkFormation() )
    return false;

  const auto now = Common::Util::getTimeMs();
  auto& events = Common::Service< Manager::EventMgr >::ref();
  events.eventStart( player, player.getId(), pInstance->getDirectorId(), Event::EventHandler::GameProgress, 0, 0 );
  pInstance->onEnterTerritory( player, pInstance->getDirectorId(), 0, 0 );
  events.eventFinish( player, pInstance->getDirectorId(), 1 );
  player.setDirectorInitialized( true );
  pInstance->updateState( now );
  pInstance->updateState( now + 1500 );
  if( pInstance->getState() != InstanceContentState::DutyInProgress )
  {
    Logger::error( "Duty did not start with one client and three companions" );
    return false;
  }
  if( !moveInsideDuty( outside ) )
    return false;
  Logger::info( "Duty starting circle contained party and released movement at commencement" );
  // Simulate one missing party link and a fallen ally far from the entrance.
  bool removed = false;
  for( auto& slot : roster.companions )
    if( auto member = slot.pActor )
    {
      if( !removed )
      {
        parties.onKick( *member, player );
        removed = true;
      }
      else
      {
        member->Chara::setPos( { 100.f, 0.f, 100.f }, false );
        member->die();
      }
    }
  player.die();
  pInstance->updateState( now + 2000 );
  pInstance->updateState( now + 10000 );
  if( pInstance->getState() != InstanceContentState::DutyInProgress )
    return false;
  pInstance->updateState( now + 14000 );
  if( pInstance->getState() != InstanceContentState::DutyReset )
    return false;
  pInstance->updateState( now + 14100 );
  pInstance->updateState( now + 17200 );
  // The world keeps ticking during the one-second transfer delay.
  OfflineParty::update( player, 2250 );
  for( const auto& slot : roster.companions )
    if( slot.pActor && ( slot.visible || player.hasSpawnedActor( slot.pActor->getId() ) ||
                         Common::Util::distance( slot.pActor->getPos(), player.getPos() ) > 0.1f ) )
      return false;
  move();
  // An in-zone return keeps the original director. No second init, entry
  // scene or coffer replay should be necessary to release the party.
  if( !player.isDirectorInitialized() || !player.isLoadingComplete() ||
      !pInstance->getEObjByName( "Entrance" )->getPermissionInvisibility() ||
      pInstance->getEncounter( "Denn" )->getStatus() != Encounter::EncounterStatus::UNINITIALIZED )
    return false;
  if( player.getStatus() != Common::ActorStatus::Dead || player.isAlive() ||
      !warps.finishWarp( player ) || player.getStatus() != Common::ActorStatus::Idle ||
      player.getHp() != player.getMaxHp() || warps.finishWarp( player ) )
    return false;
  OfflineParty::update( player, 2500 );
  pInstance->updateState( now + 22300 );
  if( !player.isAlive() || pInstance->getState() != InstanceContentState::DutyInProgress ||
      !pInstance->isPlayerBound( player.getId() ) || !player.hasCondition( Common::PlayerCondition::BoundByDuty ) ||
      player.getTerritoryId() != pInstance->getGuId() || pParty->PartyCount != 4 || progress.isCleared( 4 ) )
    return false;
  if( !checkFormation() )
    return false;
  for( const auto& slot : roster.companions )
    if( slot.pActor )
    {
      player.freePlayerSpawnId( slot.pActor->getId() );
      if( OfflineParty::canResolveAction( player, *slot.pActor ) )
        return false;
      break;
    }
  OfflineParty::update( player, 2750 );
  if( !checkFormation() )
    return false;
  Logger::info( "Duty start, resurrection window, wipe, re-entry, lost spawn and reservation passed" );

  // Repeat the wipe far enough from the entrance that the lock object
  // has to stream in again. A previously activated boss must reset once.
  auto denn = pInstance->getEncounter( "Denn" );
  denn->init();
  auto boss = denn->getBNpc( 3978771 );
  if( !boss )
    return false;
  player.setPos( boss->getPos() );
  boss->aggro( player.getAsPlayer() );
  denn->update( now + 22500 );
  if( denn->getStatus() != Encounter::EncounterStatus::ACTIVE )
    return false;
  // The player has crossed the dungeon and pulled immediately. The party must
  // catch up during combat without waiting for the encounter to reset.
  OfflineParty::update( player, 2850 );
  for( const auto& slot : roster.companions )
    if( slot.pActor && ( !slot.visible || !player.hasSpawnedActor( slot.pActor->getId() ) ||
                         Common::Util::distance( player.getPos(), slot.pActor->getPos() ) > 7.f ) )
      return false;
  Logger::info( "Distant companions regrouped during the Denn pull" );
  player.die();
  pInstance->updateState( now + 23000 );
  pInstance->updateState( now + 35000 );
  pInstance->updateState( now + 35100 );
  pInstance->updateState( now + 38200 );
  move();
  auto entrance = pInstance->getEObjByName( "Entrance" );
  if( !player.isDirectorInitialized() || !player.hasCondition( Common::PlayerCondition::BetweenAreas ) ||
      !entrance || entrance->getState() != 2 || entrance->isCollisionEnabled() ||
      !entrance->getPermissionInvisibility() || Common::Util::distance( player.getPos(), circle->center ) > 0.01f )
    return false;
  Common::Service< Manager::WarpMgr >::ref().finishWarp( player );
  OfflineParty::update( player, 2950 );
  pInstance->updateState( now + 43300 );
  auto resetBoss = denn->getBNpc( 3978771 );
  if( !resetBoss || resetBoss == boss || resetBoss->getHp() != resetBoss->getMaxHp() ||
      denn->getStatus() != Encounter::EncounterStatus::IDLE || !player.isAlive() ||
      player.hasCondition( Common::PlayerCondition::BetweenAreas ) || !checkFormation() ||
      pInstance->getState() != InstanceContentState::DutyInProgress )
    return false;
  Logger::info( "Second wipe on Denn kept the director, unlocked the entrance and restored the party" );

  // Issue Leave Duty twice before the delayed transfer runs.
  pInstance->onEventHandlerOrder( player, pInstance->getDirectorId(), InstanceContent::AbortContent, 0, 0, 0 );
  pInstance->onEventHandlerOrder( player, pInstance->getDirectorId(), InstanceContent::AbortContent, 0, 0, 0 );
  if( warps.finishWarp( player ) )
    return false;
  move();
  if( player.getTerritoryId() != pStart->getGuId() || player.hasCondition( Common::PlayerCondition::BoundByDuty ) ||
      player.hasCondition( Common::PlayerCondition::BoundByDuty48 ) ||
      !pInstance->isTerminationReady() || progress.isCleared( 4 ) || pParty->PartyCount != 8 )
    return false;
  if( !finishTransfer() )
    return false;
  OfflineParty::update( player, 3100 );
  if( roster.companions[ reserve ].pActor || pParty->PartyCount != 7 )
    return false;
  team[ reserve ].active = true;
  persist( path + ".party", Common::OfflineRoster::write( team ) );
  OfflineParty::update( player, 3600 );
  if( !roster.companions[ reserve ].pActor || pParty->PartyCount != 8 )
    return false;
  Logger::info( "Deferred launcher reserve and rejoin after wipe passed" );
  mgr.removeTerritoryInstance( pInstance->getGuId() );
  Logger::info( "Duty exit, original roster and instance cleanup passed" );

  // Use the ordinary Duty Finder path with the active virtual party. Direct
  // instance tests bypass reservation and the subsequent territory transfer.
  const auto originalLevel = player.getLevel();
  player.setLevel( 44 );
  progress.unlock( player, 20003 );
  finder.registerContentRequest( player, 208, 0 );
  finder.update();
  finder.accept( player );
  finder.update();
  move();
  auto garudaZone = mgr.getTerritoryByGuId( player.getTerritoryId() );
  auto pGaruda = garudaZone ? garudaZone->getAsInstanceContent() : nullptr;
  if( !pGaruda || pGaruda->getInstanceContentId() != 20003 || pParty->PartyCount != 4 ||
      !pGaruda->isPlayerBound( player.getId() ) || !player.hasCondition( Common::PlayerCondition::BoundByDuty ) ||
      !pGaruda->getEObjByName( "Entrance" ) || !pGaruda->getEObjByName( "sgbg_r1fa_a_rockcol" ) )
    return false;
  if( !finishTransfer() )
    return false;
  const auto garudaCircle = pGaruda->getStartCircle();
  if( !garudaCircle || Common::Util::distance( player.getPos(), { -0.112958f, -2.04253f, 17.5331f } ) > 0.02f )
    return false;
  OfflineParty::update( player, 4500 );
  OfflineParty::update( player, 5000 );
  for( const auto& slot : roster.companions )
    if( slot.pActor && ( !slot.visible || !garudaCircle->contains( slot.pActor->getPos() ) ) )
      return false;
  pGaruda->onEventHandlerOrder( player, pGaruda->getDirectorId(), InstanceContent::AbortContent, 0, 0, 0 );
  if( warps.finishWarp( player ) )
    return false;
  move();
  if( player.getTerritoryId() != pStart->getGuId() || !pGaruda->isTerminationReady() ||
      player.hasCondition( Common::PlayerCondition::BoundByDuty ) ||
      player.hasCondition( Common::PlayerCondition::BoundByDuty48 ) )
    return false;
  if( !finishTransfer() || pParty->PartyCount != 8 || progress.isCleared( 20003 ) )
    return false;
  mgr.removeTerritoryInstance( pGaruda->getGuId() );
  player.setLevel( originalLevel );
  Logger::info( "Garuda normal entrance objects and abort return passed" );

  finder.registerContentRequest( player, 202, 0 );
  finder.update();
  finder.accept( player );
  finder.update();
  const auto ids = mgr.getInstanceContentIdList( 20001 );
  if( ids.size() != 1 || pParty->PartyCount != 4 )
    return false;
  auto pTrial = mgr.getTerritoryByGuId( ids.front() )->getAsInstanceContent();
  if( !pTrial || !pTrial->isPlayerBound( player.getId() ) )
    return false;
  OfflineParty::logout( player );
  player.setConnected( false );
  move();
  if( !pTrial->isTerminationReady() || player.getTerritoryId() != pStart->getGuId() || progress.isCleared( 20001 ) )
    return false;
  mgr.removeTerritoryInstance( pTrial->getGuId() );
  pStart->removeActor( player.getAsPlayer() );
  Logger::info( "Trial disconnect before transfer released the reservation" );
  return true;
}
