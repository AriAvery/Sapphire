#include "TestSuites.h"

#include <Actor/Player.h>
#include <Actor/BNpc.h>
#include <ContentFinder/DutyProgress.h>
#include <Exd/ExdData.h>
#include <Manager/ItemMgr.h>
#include <Manager/PlayerMgr.h>
#include <Notifications/PlayerEvents.h>
#include <Database/DatabaseDef.h>
#include <Inventory/Item.h>
#include <Logging/Logger.h>
#include <Manager/EventMgr.h>
#include <Manager/MapMgr.h>
#include <Manager/ShopMgr.h>
#include <Manager/TerritoryMgr.h>
#include <Network/GameConnection.h>
#include <Network/Hive.h>
#include <Network/PacketDef/Zone/ClientZoneDef.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Network/PacketWrappers/EventPlayPacket.h>
#include <Network/PacketWrappers/ItemChangePackets.h>
#include <Network/PacketWrappers/PlayerSetupPacket.h>
#include <Network/PacketWrappers/RetainerListPacket.h>
#include <Script/NativeScriptMgr.h>
#include <Script/ScriptMgr.h>
#include <Service.h>
#include <Territory/Territory.h>

using namespace Sapphire;
using namespace Sapphire::World;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

namespace Sapphire::World::Tests
{
  static bool runShopScenes( Sapphire::Territory& zone )
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& shops = Common::Service< Manager::ShopMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto pPlayer = Entity::make_Player();
    if( pPlayer->getCharacterId() )
      return false;
    pPlayer->setId( 0x10000001 );
    pPlayer->setTerritoryId( zone.getGuId() );
    pPlayer->setTerritoryTypeId( zone.getTerritoryTypeId() );
    pPlayer->initInventory();

    const auto openService = [&]( uint32_t handler, uint16_t scene, uint64_t actor ) {
      events.eventStart( *pPlayer, actor, handler, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *pPlayer, actor, handler ) )
        return false;
      auto event = pPlayer->getEvent( handler );
      return event && event->acceptsReturn( scene );
    };
    constexpr uint32_t bell = 0xB000A, mail = 0xB0002;
    if( !openService( mail, 1, 0x40005753 ) )
      return false;
    events.handleReturnEventScene( *pPlayer, mail, 1, 0, 0, {} );
    if( pPlayer->getEventCount() || !openService( bell, 0, 0x4001249D ) )
      return false;
    for( uint8_t request : { 13, 34, 34, 14 } )
      events.handleYieldEventScene( *pPlayer, bell, 0, request, 0, {} );
    if( !pPlayer->getEvent( bell ) )
      return false;
    // The 3.3 client closes an empty roster with one sentinel word.
    events.handleReturnEventScene( *pPlayer, bell, 0, 0, 1, { 0xFFFFFFFFu } );
    if( pPlayer->getEventCount() || !openService( bell, 0, 0x4001249D ) )
      return false;
    events.handleYieldEventScene( *pPlayer, bell, 0, 7, 2, { 1, 2 } );
    if( pPlayer->getEventCount() )
      return false;
    Logger::info( "Delivery scene, bell refresh, close and invalid retainer selection passed" );

    // The Bannock's Merchant & Mender, as selected by the 3.3 client.
    constexpr uint64_t merchant = 4297529999;
    struct Category {
      uint32_t eventId;
      uint32_t count;
      uint32_t firstPrice;
    };
    const Category categories[] = { { 262225, 20, 274 }, { 262226, 10, 212 }, { 262228, 20, 85 } };
    for( const auto& category : categories )
    {
      const auto id = category.eventId;
      events.eventStart( *pPlayer, merchant, id, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *pPlayer, merchant, id ) )
        return false;
      events.handleReturnEventScene( *pPlayer, id, 0, Common::EVENT_SCENE_SUCCESS, 1, { 1 } );
      auto pEvent = pPlayer->getEvent( id );
      if( !pEvent || !pEvent->hasPlayedScene() )
        return false;

      auto params = shops.getGilShopList( *pPlayer, id );
      const auto firstBuyback = 3 + category.count;
      if( params.size() != firstBuyback + 10 * 16 || params[ 0 ] != 1 || params[ 1 ] != category.count ||
          params[ 2 ] || params[ 3 ] != category.firstPrice ||
          std::any_of( params.begin() + firstBuyback, params.end(), []( uint32_t word ) { return word != 0; } ) )
        return false;

      pEvent->getScenePlayParams()->setParams( 40, params );
      EventPlayPacket255 packet( *pPlayer, merchant, id, 40, 0 );
      if( packet.data().paramCount != params.size() || !std::equal( params.begin(), params.end(), packet.data().params ) )
        return false;

      events.handleReturnEventScene( *pPlayer, id, 40, Common::EVENT_SCENE_ERROR_TARGET_CHANGED, 0, {} );
      if( pPlayer->getEventCount() )
        return false;
    }

    if( !shops.getGilShopList( *pPlayer, 0x4ffff ).empty() ||
        shops.purchaseGilShopItem( *pPlayer, 262226, 0, 1820, 1 ) ||
        shops.sellGilShopItem( *pPlayer, 262226, Common::Bag0, 0, 1820, 1 ) )
      return false;

    // Replay the Merchant & Mender sale and short buyback request from the 3.3 client.
    constexpr uint32_t shop = 262238;
    constexpr uint64_t vendor = 4296480568;
    constexpr auto gil = Common::CurrencyType::Gil;
    const auto beforeShop = pPlayer->getConditions();
    auto waitingFor = [&]( uint16_t scene ) {
      auto event = pPlayer->getEvent( shop );
      return event && event->acceptsReturn( scene );
    };
    auto reply = [&]( uint16_t scene, std::vector< uint32_t > words ) {
      events.handleReturnEventScene( *pPlayer, shop, scene, Common::EVENT_SCENE_SUCCESS,
                                     static_cast< uint8_t >( words.size() ), words );
    };
    auto open = [&] {
      events.eventStart( *pPlayer, vendor, shop, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *pPlayer, vendor, shop ) )
        return false;
      reply( 0, { 1 } );
      return waitingFor( 40 );
    };
    pPlayer->setConfigFlags( Common::StoreNewItemsInArmouryChest );
    pPlayer->addCurrency( gil, 783 );
    if( !open() )
      return false;
    reply( 40, { 0, 99 } );
    if( !waitingFor( 40 ) || pPlayer->getCurrency( gil ) != 783 )
      return false;
    std::vector< uint32_t > buy{ 0, 1, 0, 2, 783, 1, 1824 };
    buy.resize( 255 );
    reply( 40, buy );
    auto weapon = pPlayer->getItemAt( Common::ArmoryMain, 0 );
    auto purchase = shops.getGilShopUpdate( *pPlayer, shop, 1, 1824, 2 );
    if( !waitingFor( 40 ) || !weapon || weapon->getId() != 1824 || pPlayer->getCurrency( gil ) ||
        purchase.size() != 19 || purchase[ 7 ] != 1 )
    {
      Logger::error( "Merchant purchase failed, gil {}", pPlayer->getCurrency( gil ) );
      return false;
    }
    ItemChangePackets grant( pPlayer->getId(), 42, Common::ArmoryMain, 0, *weapon, true );
    if( !grant.create || grant.contents->data().item.catalogId != 1824 ||
        grant.create->data().srcStorageId != Common::ArmoryMain || grant.create->data().dstCatalogId != 1824 ||
        grant.update->data().srcCatalogId != 1824 || grant.update->data().dstEntity != Common::INVALID_GAME_OBJECT_ID ||
        grant.update->data().dstContainerIndex != -1 || grant.batch->data().packetNum != 3 ||
        grant.batch->data().operationType != Common::ITEM_OPERATION_TYPE_UPDATEITEM ||
        grant.create->data().contextId != grant.update->data().contextId || grant.batch->data().operationId != 42 )
      return false;
    ItemChangePackets change( pPlayer->getId(), 43, Common::ArmoryMain, 0, *weapon, false );
    if( change.create || change.batch->data().packetNum != 2 || change.update->data().contextId != 43 )
      return false;
    weapon->setDurability( 17625 );
    weapon->setStain( 2 );
    weapon->materia[ 0 ] = { 1, 2 };
    std::vector< uint32_t > sell{ 0, 2, Common::ArmoryMain, 0, 16, 1, 1824 };
    sell.resize( 255 );
    reply( 40, sell );
    if( !waitingFor( 40 ) || pPlayer->getItemAt( Common::ArmoryMain, 0 ) ||
        pPlayer->getCurrency( gil ) != 24 || pPlayer->getSoldItems().size() != 1 )
    {
      Logger::error( "Merchant sale failed, gil {}", pPlayer->getCurrency( gil ) );
      return false;
    }
    // A changed price, invalid slot, excessive quantity or insufficient funds must leave the sale intact.
    pPlayer->removeCurrency( gil, 1 );
    if( shops.buyBackItem( *pPlayer, 0, 1, 24 ) )
      return false;
    pPlayer->addCurrency( gil, 1 );
    if( shops.buyBackItem( *pPlayer, 1, 1, 24 ) || shops.buyBackItem( *pPlayer, 0, 2, 24 ) )
      return false;
    reply( 40, { 0, 3, 0, 1, 1 } );
    if( !waitingFor( 255 ) || pPlayer->getCurrency( gil ) != 24 || pPlayer->getSoldItems().size() != 1 )
      return false;
    reply( 255, {} );
    if( pPlayer->getEventCount() || pPlayer->getConditions() != beforeShop || !open() )
      return false;
    reply( 40, { 0, 3, 0, 1, 24 } );
    auto restored = pPlayer->getItemAt( Common::ArmoryMain, 0 );
    if( !waitingFor( 40 ) || !restored || restored->getId() != 1824 || restored->getDurability() != 17625 ||
        restored->getStain() != 2 || restored->materia[ 0 ].packed() != weapon->materia[ 0 ].packed() ||
        pPlayer->getCurrency( gil ) || !pPlayer->getSoldItems().empty() || shops.buyBackItem( *pPlayer, 0, 1, 24 ) )
      return false;
    reply( 40, { 1 } );
    if( !waitingFor( 255 ) )
      return false;
    reply( 255, {} );
    if( pPlayer->getEventCount() || pPlayer->getConditions() != beforeShop )
      return false;
    Logger::info( "Merchant purchase, sale, rejected buyback, reopen, gear restoration and scene 255 passed" );

    // Packet fields from shop_menu_purchase_distilled_water_99 and shop_menu_sell_distilled_water_99.
    pPlayer->setConfigFlags( 0 );
    pPlayer->addCurrency( gil, 297 );
    if( !shops.purchaseGilShopItem( *pPlayer, 262462, 15, 5487, 99 ) )
      return false;
    auto update = shops.getGilShopUpdate( *pPlayer, 262462, 1, 5487, 15 );
    if( update.size() != 19 || update[ 0 ] || update[ 1 ] != 1 || update[ 2 ] != 3 || update[ 3 ] != 5487 ||
        update[ 4 ] != 15 || update[ 5 ] != 28 || update[ 7 ] != 99 || update[ 8 ] )
      return false;
    if( !shops.sellGilShopItem( *pPlayer, 262462, Common::Bag0, 0, 5487, 99 ) )
      return false;
    update = shops.getGilShopUpdate( *pPlayer, 262462, 2, 5487, 0 );
    if( update.size() != 179 || update[ 0 ] || update[ 1 ] != 2 || update[ 7 ] || update[ 8 ] != 5487 ||
        update[ 18 ] != 99 || update[ 28 ] != 1 || update[ 68 ] != 262462 || update[ 98 ] != ( 30000u << 16 ) ||
        !shops.buyBackItem( *pPlayer, 0, 39, 1 ) || pPlayer->getSoldItems().empty() || pPlayer->getSoldItems().front().quantity != 60 ||
        !shops.buyBackItem( *pPlayer, 0, 60, 1 ) || pPlayer->getCurrency( gil ) || !pPlayer->getSoldItems().empty() )
      return false;

    // Two merchants with the same resale price. Opening shows the older fang
    // first, then the partial buyback refresh shows the newer water first.
    pPlayer->addCurrency( gil, 2475 );
    if( !shops.purchaseGilShopItem( *pPlayer, 262461, 31, 5442, 99 ) ||
        !shops.sellGilShopItem( *pPlayer, 262461, Common::Bag0, 1, 5442, 99 ) ||
        !shops.sellGilShopItem( *pPlayer, 262462, Common::Bag0, 0, 5487, 99 ) )
      return false;
    auto reopened = shops.getGilShopList( *pPlayer, 262462 );
    update = shops.getGilShopUpdate( *pPlayer, 262462, 2, 5487, 0 );
    if( reopened.size() != 191 || reopened[ 31 ] != 5442 || reopened[ 47 ] != 5487 ||
        reopened[ 36 ] != 262461 || reopened[ 52 ] != 262462 ||
        update.size() != 179 || update[ 8 ] != 5487 || update[ 9 ] != 5442 || !open() )
      return false;
    reply( 40, { 0, 3, 0, 1, 1 } );
    const auto& sales = pPlayer->getSoldItems();
    if( !waitingFor( 40 ) || sales.size() != 2 || sales[ 1 ].quantity != 98 || sales.front().quantity != 99 )
      return false;
    reply( 40, { 0, 3, 0, 99, 1 } );
    if( !waitingFor( 40 ) || sales.size() != 1 || sales.front().item->getId() != 5442 )
      return false;
    reply( 40, { 0, 3, 0, 98, 1 } );
    reply( 40, { 1 } );
    reply( 255, {} );
    if( !sales.empty() || pPlayer->getCurrency( gil ) || pPlayer->getEventCount() || pPlayer->getConditions() != beforeShop )
      return false;
    Logger::info( "Cross-merchant buyback order on reopen and partial repurchase passed" );

    auto empty = makeEmptyRetainerList( pPlayer->getId() );
    for( const auto byte : empty->data().roster )
      if( byte )
        return false;

    // A replacement acquired after the sale blocks a second unique item.
    auto issuance = pPlayer->addItem( 6017 );
    if( !issuance )
      return false;
    pPlayer->addSoldItem( { issuance, 1, 1, shop } );
    pPlayer->addCurrency( gil, 1 );
    if( shops.buyBackItem( *pPlayer, 0, 1, 1 ) || pPlayer->getCurrency( gil ) != 1 || sales.size() != 1 )
      return false;
    if( !pPlayer->removeItem( 6017 ) || !shops.buyBackItem( *pPlayer, 0, 1, 1 ) || !sales.empty() )
      return false;

    for( uint8_t i = 1; i <= 11; ++i )
      pPlayer->addSoldItem( { restored, i, 24, shop } );
    auto params = shops.getGilShopList( *pPlayer, 262226 );
    if( pPlayer->getSoldItems().size() != 10 || params.size() != 173 || params[ 13 ] != 1824 || params[ 14 ] != 2 ||
        params[ 15 ] != 24 || params[ 18 ] != shop || params[ 14 + 9 * 16 ] != 11 )
      return false;

    Logger::info( "Bannock gil shop scenes, stock prices, cancellation and buyback layout passed" );
    return true;
  }

  static bool checkRewardConditions( Sapphire::Territory& zone )
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto player = Entity::make_Player();
    player->setId( 0x10000002 );
    player->setTerritoryId( zone.getGuId() );
    player->setTerritoryTypeId( zone.getTerritoryTypeId() );
    player->initInventory();
    player->setClassJob( Common::ClassJob::Lancer );
    player->setLevel( 20 );
    player->setHp( 100 );
    player->setConfigFlags( Common::StoreNewItemsInArmouryChest );
    player->getQuestByIndex( 0 ) = World::Quest( 47, 255, 0 );
    const auto initial = player->getConditions();
    constexpr uint32_t handler = 65583;
    constexpr uint64_t ywain = 4296108570;
    events.eventStart( *player, ywain, handler, Event::EventHandler::Talk, 0, 0 );
    if( !scripts.onTalk( *player, ywain, handler ) || !player->getEvent( handler )->acceptsReturn( 10 ) )
      return false;
    events.handleReturnEventScene( *player, handler, 10, Common::EVENT_SCENE_SUCCESS, 2, { 1, 3006 } );
    auto body = player->getItemAt( Common::ArmoryBody, 0 );
    if( !body || body->getId() != 3006 || !player->getItemAt( Common::ArmoryMain, 0 ) ||
        !player->isQuestCompleted( 47 ) || player->getEventCount() || player->getConditions() != initial )
    {
      Logger::error( "Ywain turn-in failed, body {} quest {} events {}", body ? body->getId() : 0,
                     player->isQuestCompleted( 47 ), player->getEventCount() );
      return false;
    }
    Logger::info( "Spear of the Fearless reward choice 3006 restored the pre-event conditions" );
    return true;
  }

  static bool testCompanyMissions( Entity::Player& player )
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto& shops = Common::Service< Manager::ShopMgr >::ref();
    player.setLevel( 50 );
    player.setGrandCompany( 2 );
    player.setGrandCompanyRankAt( 1, 7 );
    player.addCurrency( Common::SerpentSeal, 17000 );
    auto& quest = player.getQuestByIndex( 0 );
    auto talk = [&]( uint32_t id, uint64_t npc, uint16_t scene ) {
      events.eventStart( player, npc, id, Event::EventHandler::Talk, 0, 0 );
      return scripts.onTalk( player, npc, id ) && player.getEvent( id ) &&
             player.getEvent( id )->acceptsReturn( scene );
    };
    auto& duties = player.getDutyProgress();
    for( auto id : { 66665u, 66668u } )
    {
      const auto duty = id == 66665 ? 13u : 5u;
      const auto contact = id == 66665 ? 4273881u : 4323577u;
      quest = Quest( static_cast< uint16_t >( id ), 0, 0 );
      if( shops.promote( player ) || !talk( id, 1141151, 0 ) )
        return false;
      events.handleReturnEventScene( player, id, 0, 0, 1, { 1 } );
      events.handleReturnEventScene( player, id, 1, 0, 0, {} );
      if( quest.getSeq() != 1 || duties.isUnlocked( duty ) || !talk( id, contact, 2 ) )
        return false;
      events.handleReturnEventScene( player, id, 2, 0, 0, {} );
      if( quest.getSeq() != 2 || !duties.isUnlocked( duty ) || !duties.complete( player, duty ) ||
          quest.getSeq() != 255 || !talk( id, 1141151, 3 ) )
        return false;
      events.handleReturnEventScene( player, id, 3, 0, 2, { 1, 0 } );
      if( !player.isQuestCompleted( id ) || player.getEventCount() )
        return false;
      if( id == 66668 )
      {
        if( shops.promote( player ) )
          return false;
        player.getHuntingLogEntry( 9 ).rank = 2;
      }
      if( !shops.promote( player ) )
        return false;
    }
    quest = Quest( 1563, 0, 0 );
    if( player.getGcRankArray()[ 1 ] != 9 || !talk( 67099, 4299727856, 0 ) )
      return false;
    events.handleReturnEventScene( player, 67099, 0, 0, 1, { 1 } );
    events.handleReturnEventScene( player, 67099, 1, 0, 0, {} );
    if( quest.getSeq() != 255 || !talk( 67099, 4742785, 2 ) )
      return false;
    events.handleReturnEventScene( player, 67099, 2, 0, 2, { 1, 0 } );
    return player.isQuestCompleted( 67099 ) && !player.getEventCount();
  }

  static bool testTurnInMap()
  {
    // Jumping at Shadows and its successor share the same North Shroud NPC.
    // Exercise the real turn-in path without a warp or a manual flag write.
    using Map = Manager::MapMgr;
    static_assert( Map::QuestCompletion == 0x1B );
    auto& maps = Common::Service< Map >::ref();
    auto player = Entity::make_Player();
    player->setId( 0x10000003 );
    auto north = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByTypeId( 154 );
    if( !north )
      return false;
    player->setTerritoryId( north->getGuId() );
    player->setTerritoryTypeId( 154 );
    player->initInventory();
    player->setClassJob( Common::ClassJob::Lancer );
    player->setLevel( 9 );
    auto offers = [ & ]( uint32_t id ) {
      const auto markers = maps.getMarkers( *player, Map::QuestCompletion );
      return std::count_if( markers.begin(), markers.end(), [ & ]( const auto& marker ) {
        return marker.layoutId == 1146890 && marker.handlerId == id && marker.iconId == 71021;
      } );
    };
    if( offers( 65706 ) != 1 || offers( 65707 ) )
      return false;
    player->updateQuest( World::Quest( 170, 255, 0 ) );
    if( offers( 65706 ) || offers( 65707 ) || player->getQuestTracking( 0 ) < 0 )
      return false;
    constexpr uint64_t npc = 0x100000000ull + 1146890;
    auto& events = Common::Service< Manager::EventMgr >::ref();
    events.eventStart( *player, npc, 65706, Event::EventHandler::Talk, 0, 0 );
    if( !Common::Service< Scripting::ScriptMgr >::ref().onTalk( *player, npc, 65706 ) ||
        !player->getEvent( 65706 ) || !player->getEvent( 65706 )->acceptsReturn( 1 ) )
      return false;
    events.handleReturnEventScene( *player, 65706, 1, 0, 1, { 1 } );
    if( !player->isQuestCompleted( 170 ) || player->hasQuest( 170 ) || player->getQuestTracking( 0 ) != -1 ||
        offers( 65706 ) || offers( 65707 ) != 1 )
      return false;
    Logger::info( "North Shroud turn-in replaced the quest offer at the same NPC without zoning" );
    return true;
  }

  static bool testRegionalTurnIns( Sapphire::Territory& zone )
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto player = Entity::make_Player();
    player->setId( 0x10000001 );
    player->setTerritoryId( zone.getGuId() );
    player->setTerritoryTypeId( zone.getTerritoryTypeId() );
    player->initInventory();
    player->setClassJob( Common::ClassJob::Carpenter );
    player->setLevel( 1 );
    auto talk = [&]( uint32_t id, uint32_t layout, uint16_t scene ) {
      const auto target = 0x100000000ull + layout;
      events.eventStart( *player, target, id, Event::EventHandler::Talk, 0, 0 );
      return scripts.onTalk( *player, target, id ) && player->getEvent( id ) &&
             player->getEvent( id )->acceptsReturn( scene );
    };

    auto& quest = player->getQuestByIndex( 1 );
    // Never Forget trades a real chicken egg while retaining the quest parcel.
    quest = Quest( 66269 - 65536, 2, 0 );
    quest.setUI8BH( 1 );
    if( !player->addItem( 4772 ) || !talk( 66269, 2073887, 3 ) )
      return false;
    player->moveItem( Common::Bag0, 0, Common::HandIn, 0 );
    events.handleReturnEventScene( *player, 66269, 3, 0, 1, { 1 } );
    events.handleReturnEventScene( *player, 66269, 4, 0, 0, {} );
    if( quest.getSeq() != 3 || quest.getUI8BH() != 1 || player->getItemAt( Common::HandIn, 0 ) )
      return false;

    // My First Saw must consume only the selected maple lumber, once.
    quest = Quest( static_cast< uint16_t >( 65741 ), 255, 0 );
    auto lumber = player->addItem( 5361 );
    if( !lumber || !talk( 65741, 1141132, 1 ) )
      return false;
    player->moveItem( Common::Bag0, 0, Common::HandIn, 0 );
    events.handleReturnEventScene( *player, 65741, 1, 0, 1, { 0 } );
    if( player->getItemAt( Common::HandIn, 0 ) != lumber || player->isQuestCompleted( 65741 ) ||
        !talk( 65741, 1141132, 1 ) )
      return false;
    events.handleReturnEventScene( *player, 65741, 1, 0, 1, { 1 } );
    events.handleReturnEventScene( *player, 65741, 100, 0, 2, { 1, 0 } );
    if( !player->isQuestCompleted( 65741 ) || player->getItemAt( Common::HandIn, 0 ) )
      return false;

    // Jaded requires a high-quality black pearl ring with Piety III.
    // A different grade stays in the trade slot. Check every socket.
    auto ring = player->createItem( 4514, 1, true );
    if( !ring )
      return false;
    player->updateContainer( Common::HandIn, 0, ring );
    if( player->getItemAt( Common::HandIn, 0 ) != ring )
      return false;
    quest = Quest( static_cast< uint16_t >( 66194 ), 1, 0 );
    auto presentRing = [ & ] {
      events.eventStart( *player, 1004093, 66194, Event::EventHandler::Talk, 0, 0 );
      scripts.getNativeScriptHandler().getScript< ScriptAPI::QuestScript >( 66194 )->onTalk( quest, *player, 1004093 );
      if( !player->getEvent( 66194 ) || !player->getEvent( 66194 )->acceptsReturn( 2 ) )
        return false;
      events.handleReturnEventScene( *player, 66194, 2, 0, 1, { 1 } );
      events.handleReturnEventScene( *player, 66194, 3, 0, 0, {} );
      return true;
    };
    ring->materia[ 0 ] = { 7, 1 };
    if( !presentRing() || quest.getSeq() != 1 || player->getItemAt( Common::HandIn, 0 ) != ring )
      return false;
    ring->materia[ 1 ] = { 7, 2 };
    if( !presentRing() || quest.getSeq() != 2 || player->getItemAt( Common::HandIn, 0 ) )
      return false;

    player->setClassJob( Common::ClassJob::Lancer );
    player->setLevel( 47 );
    struct Unlock { uint32_t id, layout, content, scene; };
    for( const auto& [ id, layout, content, scene ] : std::initializer_list< Unlock >{
           { 66300, 4253259, 9, 2 }, { 66457, 4295447, 12, 4 },
           { 66550, 4323577, 5, 2 }, { 66406, 4260169, 10, 2 },
           { 66233, 4155099, 7, 1 } } )
    {
      quest = Quest( static_cast< uint16_t >( id ), 255, 0 );
      auto& duties = player->getDutyProgress();
      duties.onQuest( *player, quest );
      DutyProgress before;
      before.restore( *player );
      if( duties.isUnlocked( content ) || before.isUnlocked( content ) || !talk( id, layout, scene ) )
        return false;
      events.handleReturnEventScene( *player, id, scene, 0, 2, { 1, 0 } );
      DutyProgress restored;
      restored.restore( *player );
      if( !player->isQuestCompleted( id ) || !duties.isUnlocked( content ) || duties.isCleared( content ) ||
          !restored.isUnlocked( content ) || restored.isCleared( content ) )
        return false;
      if( id == 66233 && ( duties.isUnlocked( 21 ) || restored.isUnlocked( 21 ) ) )
        return false;
    }
    Logger::info( "Carpenter delivery and five optional dungeon unlocks passed" );
    return true;
  }

  static bool testChocoboIssuances( Sapphire::Territory& zone )
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    struct Route
    {
      uint32_t id, keeper, chocobo;
      uint8_t company;
    };
    const Route routes[] = { { 66236, 1141052, 4165417, 2 }, { 66237, 4054927, 4165581, 1 },
                             { 66238, 3643138, 4165549, 3 } };
    for( const auto& [ id, keeper, chocobo, company ] : routes )
    {
      auto player = Entity::make_Player();
      player->setId( 0x10000001 );
      player->setTerritoryId( zone.getGuId() );
      player->setTerritoryTypeId( zone.getTerritoryTypeId() );
      player->initInventory();
      player->setClassJob( Common::ClassJob::Lancer );
      player->setLevel( 20 );
      player->setGrandCompany( company );
      auto& quest = player->getQuestByIndex( 1 );
      quest = Quest( static_cast< uint16_t >( id ), 1, 0 );
      auto issuance = player->addItem( 6016u + company );
      if( !issuance )
        return false;
      player->moveItem( Common::Bag0, 0, Common::Bag1, 2 );
      auto talk = [&]( uint32_t actor, uint16_t scene ) {
        const auto target = 0x100000000ull + actor;
        events.eventStart( *player, target, id, Event::EventHandler::Talk, 0, 0 );
        return scripts.onTalk( *player, target, id ) && player->getEvent( id ) &&
               player->getEvent( id )->acceptsReturn( scene );
      };
      // Another company's issuance must not cause the right one to be taken from a bag.
      auto wrong = player->addItem( company == 2 ? 6017 : 6018 );
      if( !wrong || !talk( keeper, 1 ) )
        return false;
      player->moveItem( Common::Bag0, 0, Common::HandIn, 0 );
      events.handleReturnEventScene( *player, id, 1, 0, 1, { 1 } );
      if( quest.getSeq() != 1 || player->getEventCount() || player->getItemAt( Common::HandIn, 0 ) != wrong ||
          player->getItemAt( Common::Bag1, 2 ) != issuance )
        return false;
      player->moveItem( Common::HandIn, 0, Common::Bag0, 0 );

      if( !talk( keeper, 1 ) )
        return false;
      player->moveItem( Common::Bag1, 2, Common::HandIn, 0 );
      events.handleReturnEventScene( *player, id, 1, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
      if( quest.getSeq() != 1 || player->getEventCount() || player->getItemAt( Common::HandIn, 0 ) != issuance )
        return false;
      player->moveItem( Common::HandIn, 0, Common::Bag1, 2 );

      if( !talk( keeper, 1 ) )
        return false;
      player->moveItem( Common::Bag1, 2, Common::HandIn, 0 );
      // The client sends one result in a two-slot packet. Ignore the unused second word.
      events.handleReturnEventScene( *player, id, 1, 0, 1, { 1, UINT32_MAX } );
      auto event = player->getEvent( id );
      if( quest.getSeq() != 2 || !event || !event->acceptsReturn( 2 ) || player->getItemAt( Common::HandIn, 0 ) ||
          Common::Service< Manager::ItemMgr >::ref().loadItem( issuance->getUId() ) )
      {
        Logger::error( "Chocobo issuance failed for quest {}, sequence {}", id, quest.getSeq() );
        return false;
      }
      // A repeated hand-in response must not close the cutscene.
      events.handleReturnEventScene( *player, id, 1, 0, 1, { 1 } );
      if( player->getEvent( id ) != event || !event->acceptsReturn( 2 ) || player->getItemAt( Common::Bag0, 0 ) != wrong )
        return false;
      events.handleReturnEventScene( *player, id, 2, 0, 0, {} );
      // The client checks both fields before it allows talking to the quest chocobo.
      auto canName = [&]() {
        return quest.getSeq() == 2 && !quest.getUI8AL() && !quest.getBitFlag8( 1 ) && !player->getEventCount();
      };
      if( !canName() || !talk( keeper, 5 ) )
        return false;
      events.handleReturnEventScene( *player, id, 5, 0, 0, {} );
      if( !canName() || !talk( chocobo, 4 ) )
        return false;
      auto naming = player->getEvent( id );
      const auto& request = naming->getSceneStringYieldCallback();
      if( !request || request( *player, 231, "" ) != std::vector< uint32_t >{ 0 } ||
          request( *player, 231, std::string( 21, 'A' ) ) != std::vector< uint32_t >{ 0 } ||
          request( *player, 231, "Cancelled" ) != std::vector< uint32_t >{ 1 } )
        return false;
      events.handleReturnEventScene( *player, id, 4, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
      if( request || !canName() || !player->getBuddyName().empty() || player->hasMount( 1 ) || !talk( chocobo, 4 ) )
        return false;
      events.handleYieldStringEventScene( *player, id, 5, 231, "Stale" );
      events.handleYieldStringEventScene( *player, id, 4, 230, "Wrong" );
      events.handleReturnEventScene( *player, id, 4, 0, 0, {} );
      if( !canName() || !player->getBuddyName().empty() || !talk( chocobo, 4 ) )
        return false;

      // The client waits for SetMyChocoboName to resume before returning scene 4.
      Network::GameConnection connection( std::make_shared< Network::Hive >(), nullptr );
      Network::Packets::FFXIVARR_IPC_HEADER header{};
      header.type = Network::Packets::WorldPackets::Client::YieldEventSceneString8;
      Network::Packets::WorldPackets::Client::FFXIVIpcYieldEventSceneString8 yield{};
      yield.handlerId = id;
      yield.sceneId = 4;
      yield.yieldId = 231;
      std::memcpy( yield.result, "Chewchew", sizeof( yield.result ) );
      Network::Packets::FFXIVARR_PACKET_RAW packet{};
      packet.data.resize( sizeof( header ) + sizeof( yield ) );
      std::memcpy( packet.data.data(), &header, sizeof( header ) );
      std::memcpy( packet.data.data() + sizeof( header ), &yield, sizeof( yield ) );
      connection.yieldEventString( packet, *player );
      if( !player->getEvent( id ) || !player->getEvent( id )->acceptsReturn( 4 ) || quest.getSeq() != 2 )
        return false;
      events.handleReturnEventScene( *player, id, 4, 0, 0, {} );
      PlayerSetupPacket setup( *player );
      if( player->getBuddyName() != "Chewchew" || std::string( setup.data().BuddyName ) != "Chewchew" ||
          quest.getSeq() != 255 || quest.getUI8AL() != 1 || !talk( keeper, 6 ) )
        return false;
      events.handleReturnEventScene( *player, id, 6, 0, 2, { 1, 0 } );
      if( !player->isQuestCompleted( id ) || !player->hasMount( 1 ) || player->getEventCount() )
        return false;
    }
    Logger::info( "All three My Little Chocobo issuance hand-ins and mount unlocks passed" );
    return true;
  }

  static bool testCompanyCounter( Sapphire::Territory& zone )
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& shops = Common::Service< Manager::ShopMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto& exd = Common::Service< Data::ExdData >::ref();
    auto player = Entity::make_Player();
    player->setId( 0x10000001 );
    player->setTerritoryId( zone.getGuId() );
    player->setTerritoryTypeId( zone.getTerritoryTypeId() );
    player->initInventory();
    player->setClassJob( Common::ClassJob::Lancer );
    player->setLevel( 20 );
    player->setGrandCompany( 2 );
    player->setRewardFlag( Common::UnlockEntry::HuntingLog );
    constexpr auto seals = Common::CurrencyType::SerpentSeal;
    constexpr uint32_t shop = 1441794, officer = 720969;
    auto open = [&]( uint32_t id, uint64_t actor ) {
      events.eventStart( *player, actor, id, Event::EventHandler::Talk, 0, 0 );
      return scripts.onTalk( *player, actor, id ) && player->getEvent( id ) && player->getEvent( id )->acceptsReturn( 0 );
    };
    auto reply = [&]( uint32_t id, uint16_t scene, std::vector< uint32_t > args ) {
      events.handleReturnEventScene( *player, id, scene, Common::EVENT_SCENE_SUCCESS, static_cast< uint8_t >( args.size() ), args );
    };
    const auto initial = player->getConditions();
    if( !open( shop, 4298942322 ) )
      return false;
    reply( shop, 0, {} );
    if( !player->getEvent( shop ) || !player->getEvent( shop )->acceptsReturn( 10 ) )
      return false;
    reply( shop, 10, { 0, 6, 6018, 200, 2, 1, 10 } );
    if( !player->getSlotsOfItemsInInventory( 6018 ).empty() )
      return false;

    // Completing the first Twin Adder entry pays seals just once.
    auto target = exd.getRow< Excel::MonsterNoteTarget >( 125 );
    auto info = std::make_shared< Common::BNpcCacheEntry >();
    info->NameId = target->data().Monster;
    info->BaseId = 1;
    Entity::BNpc npc( 0x40000001, info, zone );
    for( int i = 0; i < 4; ++i )
      Common::Service< Manager::PlayerMgr >::ref().onNpcKillCredited( { *player, npc } );
    if( player->getCurrency( seals ) != 240 || player->getHuntingLogEntry( 9 ).entries[ 0 ][ 0 ] != 3 )
      return false;
    reply( shop, 10, { 0, 6, 6018, 1, 2, 1, 10 } );
    reply( shop, 10, { 0, 6, 6017, 200, 2, 1, 1 } );
    reply( shop, 10, { 0, 6, 6018, 200, 2, 1, 10 } );
    reply( shop, 10, { 0, 0, 5594, 36, 2, 3, 10 } );
    reply( shop, 10, { 1, 0, 0, 0, 0, 0, 0 } );
    if( player->getCurrency( seals ) != 4 || player->getSlotsOfItemsInInventory( 6018 ).size() != 1 ||
        player->getEventCount() || player->getConditions() != initial )
      return false;

    using Result = Manager::ShopMgr::ExchangeResult;
    player->addCurrency( seals, 1996 );
    if( shops.exchangeSeals( *player, shop, 10, 6, 6018, 1, 200 ) != Result::AlreadyOwned ||
        shops.exchangeSeals( *player, shop, 10, 10, 4568, 1, 1010 ) != Result::RankRequired ||
        shops.exchangeSeals( *player, shop, 10, 255, 5594, 1, 12 ) == Result::Success ||
        shops.exchangeSeals( *player, shop, 10, 0, 5594, 0, 0 ) == Result::Success ||
        player->getCurrency( seals ) != 2000 )
      return false;

    for( auto choice : { 4u, 3u, 1u, 2u } )
    {
      if( !open( officer, 4298942321 ) )
        return false;
      reply( officer, 0, { 1 } );
      if( !player->getEvent( officer ) || !player->getEvent( officer )->acceptsReturn( 1 ) )
        return false;
      reply( officer, 1, { choice } );
      if( choice == 1 )
        reply( 720971, 0, { UINT32_MAX } );
      if( choice == 3 )
        reply( officer, 3, {} );
      if( choice == 2 )
      {
        reply( officer, 2, { 1 } );
        reply( officer, 4, { 0 } );
      }
      if( player->getEventCount() || player->getConditions() != initial )
        return false;
    }
    if( player->getGcRankArray()[ 1 ] != 2 || player->getCurrency( seals ) || shops.promote( *player ) )
      return false;
    for( uint8_t gc : { 1, 3 } )
    {
      player->setGrandCompany( gc );
      auto currency = static_cast< Common::CurrencyType >( Common::StormSeal + gc - 1 );
      player->addCurrency( currency, 200 );
      if( shops.exchangeSeals( *player, 0x160000 + gc, 1 + ( gc - 1 ) * 9, 6, 6016 + gc, 1, 200 ) != Result::Success ||
          player->getCurrency( currency ) )
        return false;
    }
    if( !testCompanyMissions( *player ) )
    {
      Logger::error( "Grand Company promotion mission or Hunt unlock failed" );
      return false;
    }
    Logger::info( "Grand Company exchanges, hunting log seals, officer menu, promotions and Hunt unlock passed" );
    return true;
  }

  bool testGilShops( Sapphire::Territory& zone )
  {
    // Like InventoryTests, only use the unassigned character when the fixture is empty.
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
    auto row = db.queryOne( "SELECT (SELECT COUNT(*) FROM charaglobalitem WHERE CharacterId = 0) + "
                            "(SELECT COUNT(*) FROM charaiteminventory WHERE CharacterId = 0)" );
    if( !row || row->get< uint32_t >( 1 ) )
      return false;
    // Reclamation's Solar return grants an item, so run the story checks inside the inventory fixture.
    const bool layers = testStoryLayerSets();
    if( layers )
      Logger::info( "Story layer selection for all five territories, login and re-entry passed" );
    else
      Logger::error( "Quest-dependent InitZone layer selection failed" );
    const bool passed = layers && runShopScenes( zone ) && checkRewardConditions( zone ) && testCompanyCounter( zone ) &&
                        testChocoboIssuances( zone ) && testRegionalTurnIns( zone ) && testTurnInMap() && testJobUnlocks();
    db.execute( "DELETE FROM charaglobalitem WHERE CharacterId = 0" );
    return passed;
  }
}// namespace Sapphire::World::Tests
