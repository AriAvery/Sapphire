#include "HousingMgr.h"
#include <Logging/Logger.h>
#include <Database/DatabaseDef.h>
#include <Exd/ExdData.h>
#include <Network/PacketContainer.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Network/PacketWrappers/ActorControlPacket.h>
#include <Network/PacketWrappers/ActorControlSelfPacket.h>
#include <Network/CommonActorControl.h>
#include <Network/GameConnection.h>
#include <Network/Util/PacketUtil.h>

#include <unordered_map>
#include <cstring>
#include <Service.h>
#include <Session.h>

#include "Actor/Player.h"
#include "Actor/EventObject.h"
#include "Event/EventDefs.h"

#include "TerritoryMgr.h"
#include "Territory/HousingZone.h"
#include "Territory/Housing/HousingInteriorTerritory.h"
#include "EventMgr.h"
#include "Territory/Land.h"
#include "WorldServer.h"
#include "Territory/House.h"
#include "InventoryMgr.h"
#include "PlayerMgr.h"
#include "Inventory/HousingItem.h"
#include "Inventory/ItemContainer.h"
#include "Util/UtilMath.h"

using namespace Sapphire;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Network;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

namespace
{
  uint64_t estateKey( Common::LandIdent ident )
  {
    uint64_t key;
    static_assert( sizeof( key ) == sizeof( ident ) );
    std::memcpy( &key, &ident, sizeof( key ) );
    return key;
  }

  // Slot inserts must fail on a conflict rather than evict an existing furnishing.
  void putSlot( Db::Transaction& tx, Entity::Player& player, Common::LandIdent ident,
                const ItemContainerPtr& container, uint16_t slot, const ItemPtr& item )
  {
    tx.execute( Db::LAND_INV_UP, estateKey( ident ), container->getId(), slot, item->getUId() );
    player.changeSlot( container, slot, item );
  }

  void clearSlot( Db::Transaction& tx, Entity::Player& player, Common::LandIdent ident,
                  const ItemContainerPtr& container, uint16_t slot, const ItemPtr& item )
  {
    if( tx.execute( Db::LAND_INV_DEL, estateKey( ident ), container->getId(), slot, item->getUId() ) != 1 )
      throw Mysql::Error( "Estate inventory changed during transfer" );
    tx.execute( Db::LAND_INV_DEL_ITEMPOS, item->getUId() );
    player.changeSlot( container, slot, nullptr );
  }

  void moveFurnishing( Inventory::HousingItem& item, Common::Vector3 pos, float rot )
  {
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
    db.execute( Db::LAND_INV_MOVE, pos.x, pos.y, pos.z, rot, item.getUId() );
    item.setPos( pos );
    item.setRot( rot );
  }
}

HousingMgr::HousingMgr()
{
  m_containerMap[ 0 ] = std::make_pair( Common::InventoryType::HousingInteriorPlacedItems1, Common::InventoryType::HousingInteriorStoreroom1 );
  m_containerMap[ 1 ] = std::make_pair( Common::InventoryType::HousingInteriorPlacedItems2, Common::InventoryType::HousingInteriorStoreroom2 );
  m_containerMap[ 2 ] = std::make_pair( Common::InventoryType::HousingInteriorPlacedItems3, Common::InventoryType::HousingInteriorStoreroom3 );
  m_containerMap[ 3 ] = std::make_pair( Common::InventoryType::HousingInteriorPlacedItems4, Common::InventoryType::HousingInteriorStoreroom4 );
  m_containerMap[ 4 ] = std::make_pair( Common::InventoryType::HousingInteriorPlacedItems5, Common::InventoryType::HousingInteriorStoreroom5 );
  m_containerMap[ 5 ] = std::make_pair( Common::InventoryType::HousingInteriorPlacedItems6, Common::InventoryType::HousingInteriorStoreroom6 );
  m_containerMap[ 6 ] = std::make_pair( Common::InventoryType::HousingInteriorPlacedItems7, Common::InventoryType::HousingInteriorStoreroom7 );
  m_containerMap[ 7 ] = std::make_pair( Common::InventoryType::HousingInteriorPlacedItems8, Common::InventoryType::HousingInteriorStoreroom8 );

  m_internalPlacedItemContainers =
  {
    Common::InventoryType::HousingInteriorPlacedItems1,
    Common::InventoryType::HousingInteriorPlacedItems2,
    Common::InventoryType::HousingInteriorPlacedItems3,
    Common::InventoryType::HousingInteriorPlacedItems4,
    Common::InventoryType::HousingInteriorPlacedItems5,
    Common::InventoryType::HousingInteriorPlacedItems6,
    Common::InventoryType::HousingInteriorPlacedItems7,
    Common::InventoryType::HousingInteriorPlacedItems8,
  };

  m_internalStoreroomContainers =
  {
    Common::InventoryType::HousingInteriorStoreroom1,
    Common::InventoryType::HousingInteriorStoreroom2,
    Common::InventoryType::HousingInteriorStoreroom3,
    Common::InventoryType::HousingInteriorStoreroom4,
    Common::InventoryType::HousingInteriorStoreroom5,
    Common::InventoryType::HousingInteriorStoreroom6,
    Common::InventoryType::HousingInteriorStoreroom7,
    Common::InventoryType::HousingInteriorStoreroom8,
  };
}

HousingMgr::~HousingMgr() = default;

bool HousingMgr::init()
{
  Logger::info( "HousingMgr: Caching housing land init data" );
  //LAND_SEL_ALL

  // 12 wards per territory, 2 territories
  m_landCache.reserve( 12 * 2 );

  initLandCache();

  Logger::debug( "HousingMgr: Checking land counts" );

  size_t houseCount = 0;
  for( auto& landSet : m_landCache )
  {
    auto count = landSet.second.size();

    houseCount += count;

    if( landSet.second.size() != 60 )
    {
      Logger::fatal( "LandSet {0} is missing land entries. Only have {1} land entries.", landSet.first, count );
      return false;
    }
  }

  Logger::info( "HousingMgr: Cached {0} houses", houseCount );

  /////

  if( !loadEstateInventories() )
    return false;

  return true;
}

bool HousingMgr::loadEstateInventories()
{
  Logger::info( "HousingMgr: Loading inventories for estates" );

  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

  uint32_t itemCount = 0;
  for( auto row : db.query( Db::LAND_INV_SEL_ALL ) )
  {
    //uint64_t uId, uint32_t catalogId, uint64_t model1, uint64_t model2, bool isHq
    auto ident = row.get< uint64_t >( "LandIdent" );
    auto containerId = row.get< uint16_t >( "ContainerId" );
    auto itemId = row.get< uint64_t >( "ItemId" );
    auto slot = row.get< uint16_t >( "SlotId" );
    auto catalogId = row.get< uint32_t >( "catalogId" );
    auto stain = row.get< uint8_t >( "stain" );
    if( !catalogId )
    {
      Logger::error( "Missing item {} in estate {}", itemId, ident );
      return false;
    }
    auto item = Inventory::make_HousingItem( itemId, catalogId );
    item->setStain( stain );
    item->setStackSize( row.get< uint32_t >( "stack" ) );
    item->setHq( ( row.get< uint32_t >( "flags" ) & 1 ) != 0 );

    // set world pos on item if its in an placed item container
    if( isPlacedItemsInventory( static_cast< Common::InventoryType >( containerId ) ) )
    {
      item->setPos( {
        row.get< float >( "PosX" ),
        row.get< float >( "PosY" ),
        row.get< float >( "PosZ" )
      } );

      item->setRot( row.get< float >( "Rotation" ) );
    }

    ContainerIdToContainerMap& estateInv = m_estateInventories[ ident ];

    // check if containerId exists, it always should - if it doesn't, something went wrong
    auto container = estateInv.find( containerId );
    if( container == estateInv.end() )
    {
      Logger::warn( "Skipping item#{0} for ident#{1} - container#{2} doesn't exist for estate.",
                    itemId, ident, containerId );

      continue;
    }

    container->second->setItem( static_cast< uint8_t >( slot ), item );

    itemCount++;
  }

  Logger::debug( "HousingMgr: Loaded {0} inventory items", itemCount );

  return true;
}

void HousingMgr::initLandCache()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

  for( auto row : db.query( Db::LAND_SEL_ALL ) )
  {
    LandCacheEntry entry;

    // land stuff
    entry.m_landSetId = row.get< uint64_t >( "LandSetId" );
    entry.m_landId = static_cast< uint16_t >( row.get< uint32_t >( "LandId" ) );

    entry.m_type = static_cast< Common::LandType >( row.get< uint32_t >( "Type" ) );
    entry.m_size = static_cast< Common::HouseSize >( row.get< uint8_t >( "Size" ) );
    entry.m_status = static_cast< Common::HouseStatus >( row.get< uint8_t >( "Status" ) );
    entry.m_currentPrice = row.get< uint64_t >( "LandPrice" );
    entry.m_updateTime = row.get< uint64_t >( "UpdateTime" );
    entry.m_ownerId = row.get< uint64_t >( "OwnerId" );

    entry.m_houseId = row.get< uint64_t >( "HouseId" );

    // house stuff
    entry.m_estateWelcome = row.get< std::string >( "Welcome" );
    entry.m_estateComment = row.get< std::string >( "Comment" );
    entry.m_estateName = row.get< std::string >( "HouseName" );
    entry.m_buildTime = row.get< uint64_t >( "BuildTime" );
    entry.m_endorsements = row.get< uint64_t >( "Endorsements" );
    entry.m_hasAetheryte = row.get< bool >( "Aetheryte" );

    m_landCache[ entry.m_landSetId ].push_back( entry );

    uint16_t maxExternalItems = 0;
    uint16_t maxInternalItems = 0;

    // init inventory containers
    switch( entry.m_size )
    {
      case Common::HouseSize::HOUSE_SIZE_S:
        entry.m_maxPlacedExternalItems = 20;
        entry.m_maxPlacedInternalItems = 100;
        break;
      case Common::HouseSize::HOUSE_SIZE_M:
        entry.m_maxPlacedExternalItems = 30;
        entry.m_maxPlacedInternalItems = 150;
        break;
      case Common::HouseSize::HOUSE_SIZE_L:
        entry.m_maxPlacedExternalItems = 40;
        entry.m_maxPlacedInternalItems = 200;
        break;
      default:
        // this should never ever happen, if it does the db is fucked
        Logger::error( "HousingMgr: Plot {0} in landset {1} has an invalid land size, defaulting to cottage.",
                       entry.m_landId, entry.m_landSetId );
        entry.m_maxPlacedExternalItems = 20;
        entry.m_maxPlacedInternalItems = 200;
        break;
    }

    // setup containers
    // todo: this is pretty garbage
    Common::LandIdent ident;
    ident.territoryTypeId = static_cast< int16_t >( entry.m_landSetId >> 16 );
    ident.wardNum = static_cast< int16_t >( entry.m_landSetId & 0xFFFF );
    ident.landId = static_cast< int16_t >( entry.m_landId );
    ident.worldId = 67;

    auto& containers = getEstateInventory( ident );

    auto makeContainer = [ &containers ]( Common::InventoryType type, uint16_t size )
    {
      containers[ type ] = make_ItemContainer( type, size, "houseiteminventory", false, false );
    };

    uint16_t count = 0;
    for( int i = 0; i < 8; ++i )
    {
      if( count > entry.m_maxPlacedInternalItems )
        break;

      auto& pair = m_containerMap[ i ];

      makeContainer( pair.first, 50 );
      makeContainer( pair.second, 50 );

      count += 50;
    }

    // exterior
    makeContainer( Common::InventoryType::HousingExteriorPlacedItems, entry.m_maxPlacedExternalItems );
    makeContainer( Common::InventoryType::HousingExteriorStoreroom, entry.m_maxPlacedExternalItems );

    // fixed containers
    makeContainer( Common::InventoryType::HousingInteriorAppearance, 20 );
    makeContainer( Common::InventoryType::HousingExteriorAppearance, 20 );

  }
}


uint32_t HousingMgr::toLandSetId( int16_t territoryTypeId, int16_t wardId ) const
{
  return ( static_cast< uint32_t >( territoryTypeId ) << 16 ) | wardId;
}

LandPtr HousingMgr::getLandByOwnerId( uint64_t id )
{

  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto row = db.queryOne( "SELECT LandSetId, LandId FROM land WHERE OwnerId = " + std::to_string( id ) );

  if( !row )
    return nullptr;

  auto landSetId = row->get< uint32_t >( 1 );
  auto landId = row->get< uint32_t >( 2 );

  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
  auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );
  if( !hZone )
    return nullptr;

  return hZone->getLand( static_cast< uint8_t >( landId ) );
}

void HousingMgr::sendLandSignOwned( Entity::Player& player, const Common::LandIdent ident )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto& playerMgr = Common::Service< World::Manager::PlayerMgr >::ref();
  player.setActiveLand( static_cast< uint8_t >( ident.landId ), static_cast< uint8_t >( ident.wardNum ) );

  auto landSetId = toLandSetId( ident.territoryTypeId, ident.wardNum );

  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
  auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );

  if( !hZone )
    return;

  auto land = hZone->getLand( static_cast< uint8_t >( ident.landId ) );
  if( !land )
    return;

  auto landInfoSignPacket = makeZonePacket< FFXIVIpcHousingProfile >( player.getId() );
  landInfoSignPacket->data().Size = land->getSize();
  landInfoSignPacket->data().Welcome = static_cast< uint8_t >( land->getLandType() );
  landInfoSignPacket->data().LandId = ident;
  //landInfoSignPacket->data().houseIconAdd = land->getSharing();
  landInfoSignPacket->data().OwnerId = player.getCharacterId(); // todo: should be real owner contentId, not player.contentId()

  if( auto house = land->getHouse() )
  {
    std::strcpy( landInfoSignPacket->data().Name, house->getHouseName().c_str() );
    std::strcpy( landInfoSignPacket->data().Greeting, house->getHouseGreeting().c_str() );
  }

  uint64_t characterId = land->getOwnerId();

  std::string playerName = playerMgr.getPlayerNameFromDb( characterId );

  memcpy( &landInfoSignPacket->data().OwnerName, playerName.c_str(), playerName.size() );

  server.queueForPlayer( player.getCharacterId(), landInfoSignPacket );
}

void HousingMgr::sendLandSignFree( Entity::Player& player, const Common::LandIdent ident )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  player.setActiveLand( static_cast< uint8_t >( ident.landId ), static_cast< uint8_t >( ident.wardNum ) );

  auto landSetId = toLandSetId( ident.territoryTypeId, ident.wardNum );
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
  auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );

  if( !hZone )
    return;

  auto land = hZone->getLand( static_cast< uint8_t >( ident.landId ) );
  if( !land )
    return;

  auto plotPricePacket = makeZonePacket< FFXIVIpcHousingAuction >( player.getId() );
  plotPricePacket->data().Price = land->getCurrentPrice();
  plotPricePacket->data().Timer = land->getDevaluationTime();

  server.queueForPlayer( player.getCharacterId(), plotPricePacket );
}

LandPurchaseResult HousingMgr::purchaseLand( Entity::Player& player, HousingZone& zone, uint16_t plot, uint8_t state )
{
  auto pLand = zone.getLand( plot );
  if( !pLand )
    return LandPurchaseResult::ERR_INTERNAL;

  auto plotPrice = pLand->getCurrentPrice();
  auto gilAvailable = player.getCurrency( Common::CurrencyType::Gil );

  if( pLand->getStatus() != Common::HouseStatus::ForSale )
    return LandPurchaseResult::ERR_NOT_AVAILABLE;

  if( gilAvailable < plotPrice )
    return LandPurchaseResult::ERR_NOT_ENOUGH_GIL;


  switch( static_cast< LandPurchaseMode >( state ) )
  {
    case LandPurchaseMode::FC:
      PlayerMgr::sendDebug( player, "Free company house purchase aren't supported at this time." );
      return LandPurchaseResult::ERR_INTERNAL;
    case LandPurchaseMode::PRIVATE:
    {

      auto pOldLand = getLandByOwnerId( player.getCharacterId() );

      if( pOldLand )
        return LandPurchaseResult::ERR_NO_MORE_LANDS_FOR_CHAR;

      player.removeCurrency( Common::CurrencyType::Gil, plotPrice );
      pLand->setOwnerId( player.getCharacterId() );
      pLand->setStatus( Common::HouseStatus::Sold );
      pLand->setLandType( Common::LandType::Private );

      player.setLandFlags( Common::LandFlagsSlot::Private, 0, pLand->getLandIdent() );

      sendLandFlagsSlot( player, Common::LandFlagsSlot::Private );

      //pLand->setLandName( "Private Estate" + std::to_string( pHousing->getWardNum() ) + "-" + std::to_string( plot )   );
      pLand->updateLandDb();

      zone.sendLandUpdate( plot );
      return LandPurchaseResult::SUCCESS;
    }

    default:
      return LandPurchaseResult::ERR_INTERNAL;
  }

}

bool HousingMgr::relinquishLand( Entity::Player& player, HousingZone& zone, uint8_t plot )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  // TODO: Fix "permissions" being sent incorrectly
  // TODO: Add checks for land state before relinquishing

  auto pLand = zone.getLand( plot );
  
  // can't relinquish when you are not the owner
  // TODO: actually use permissions here for FC houses
  if( !pLand || !hasPermission( player, *pLand, 0 ) )
  {
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), ActorControl::LogMsg, 3304 );
    return false;
  }

  // unable to relinquish if there is a house built
  // TODO: additionally check for yard items
  if( pLand->getHouse() )
  {
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), ActorControl::LogMsg, 3315 );
    return false;
  }

  auto plotMaxPrice = pLand->getCurrentPrice();

  pLand->setCurrentPrice( pLand->getMaxPrice() );
  pLand->setOwnerId( 0 );
  pLand->setStatus( Common::HouseStatus::ForSale );
  pLand->setLandType( Common::LandType::none );
  pLand->updateLandDb();

  Common::LandIdent ident { 0xFF, 0xFF, 0xFF, 0xFF };

  player.setLandFlags( Common::LandFlagsSlot::Private, 0, ident );

  sendLandFlagsSlot( player, Common::LandFlagsSlot::Private );

  Network::Util::Packet::sendActorControlSelf( player, player.getId(), ActorControl::LogMsg, 3351, 0x1AA, pLand->getLandIdent().wardNum + 1, plot + 1 );
  zone.sendLandUpdate( plot );
  return true;
}

void HousingMgr::sendWardLandInfo( Entity::Player& player, uint8_t wardId, uint16_t territoryTypeId )
{
  auto& server = Common::Service< World::WorldServer >::ref();

  auto landSetId = toLandSetId( territoryTypeId, wardId );

  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
  auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );

  if( !hZone )
    return;

  auto wardInfoPacket = makeZonePacket< FFXIVIpcHousingProfileList >( player.getId() );
  wardInfoPacket->data().LandSetId.wardNum = wardId;
  wardInfoPacket->data().LandSetId.territoryTypeId = static_cast< int16_t >( territoryTypeId );

  // todo: properly get worldId
  wardInfoPacket->data().LandSetId.worldId = 67;

  for( int i = 0; i < 60; i++ )
  {
    auto land = hZone->getLand( i );
    assert( land );

    auto& entry = wardInfoPacket->data().ProfileList[ i ];

    // retail always sends the house price in this packet, even after the house has been Sold
    // so I guess we do the same
    entry.price = land->getCurrentPrice();


    if( land->getStatus() == Common::HouseStatus::ForSale )
    {
    //  entry.status |= Common::HouseStatus::ForSale;
      continue;
    }

    if( auto house = land->getHouse() )
    {
      if( !house->getHouseGreeting().empty() )
        entry.status |= Common::WardlandFlags::HasEstateGreeting;
    }

    switch( land->getLandType() )
    {
      case Common::LandType::FreeCompany:
        entry.status |= Common::WardlandFlags::IsEstateOwned | Common::WardlandFlags::IsFreeCompanyEstate;

        // todo: send FC name

        break;

      case Common::LandType::Private:
      {
        entry.status |= Common::WardlandFlags::IsEstateOwned;
        // Disabled. No more name in Info
        auto owner = land->getOwnerId();

        auto playerName = playerMgr().getPlayerNameFromDb( owner );
        memcpy( &entry.name, playerName.c_str(), playerName.size() );

        break;
      }
      default:
        break;
    }

    // todo: check we have an estate message and set the flag
    // todo: check if estate allows public entry
  }

  server.queueForPlayer( player.getCharacterId(), wardInfoPacket );
}

void HousingMgr::sendEstateGreeting( Entity::Player& player, const Common::LandIdent ident )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto landSetId = toLandSetId( ident.territoryTypeId, ident.wardNum );
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
  auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );

  if( !hZone )
    return;

  auto land = hZone->getLand( static_cast< uint8_t >( ident.landId ) );
  if( !land )
    return;

  auto house = land->getHouse();
  if( !house )
    return;

  auto greetingPacket = makeZonePacket< FFXIVIpcHousingGreeting >( player.getId() );

  greetingPacket->data().LandId = ident;

  auto greeting = house->getHouseGreeting();
  memcpy( &greetingPacket->data().Greeting, greeting.c_str(), greeting.size() );

  server.queueForPlayer( player.getCharacterId(), greetingPacket );
}

bool HousingMgr::initHouseModels( Db::Transaction& tx, Entity::Player& player, Common::LandIdent ident, uint32_t presetCatalogId )
{
  auto& houseInventory = getEstateInventory( ident );
  auto& exdData = Common::Service< Sapphire::Data::ExdData >::ref();
  auto preset = exdData.getRow< Excel::HousingPreset >( getItemAdditionalData( presetCatalogId ) );
  if( !preset )
    return false;

  // remove preset item
  Inventory::InventoryContainerPair foundItem;
  if( !player.findFirstItemWithId( presetCatalogId, foundItem ) )
    return false;

  auto permit = player.dropInventoryItem( foundItem.first, foundItem.second );
  if( !permit || permit->getStackSize() != 1 )
    return false;
  putSlot( tx, player, ident, houseInventory.at( Common::HousingExteriorAppearance ), Common::HousePermit, permit );
  auto invMap = std::map< uint16_t, std::map< uint32_t, int32_t > >
  {
    // external
    {
      Common::InventoryType::HousingExteriorAppearance,
      {
        { Common::HouseExteriorSlot::ExteriorRoof, preset->data().Roof },
        { Common::HouseExteriorSlot::ExteriorWall, preset->data().Wall },
        { Common::HouseExteriorSlot::ExteriorWindow, preset->data().Window },
        { Common::HouseExteriorSlot::ExteriorDoor, preset->data().Door }
      }
    },

    // internal
    {
      Common::InventoryType::HousingInteriorAppearance,
      {
        // lobby/middle floor
        { Common::HouseInteriorSlot::InteriorWall, preset->data().Interior[ 0 ] },
        { Common::HouseInteriorSlot::InteriorFloor, preset->data().Interior[ 1 ] },
        { Common::HouseInteriorSlot::InteriorLight, preset->data().Interior[ 2 ] },

        // attic
        { Common::HouseInteriorSlot::InteriorWall_Attic, preset->data().Interior[ 3 ] },
        { Common::HouseInteriorSlot::InteriorFloor_Attic, preset->data().Interior[ 4 ] },
        { Common::HouseInteriorSlot::InteriorLight_Attic, preset->data().Interior[ 5 ] },

        // basement
        { Common::HouseInteriorSlot::InteriorWall_Basement, preset->data().Interior[ 6 ] },
        { Common::HouseInteriorSlot::InteriorFloor_Basement, preset->data().Interior[ 7 ] },
        { Common::HouseInteriorSlot::InteriorLight_Basement, preset->data().Interior[ 8 ] },
      }
    }
  };

  // Create and link all parts before publishing the house.
  for( auto& destContainer : invMap )
  {
    auto& container = houseInventory[ destContainer.first ];

    for( auto& itemIt : destContainer.second )
    {
      // small houses attic is just 0, ignore them
      if( itemIt.second == 0 )
        continue;

      auto pItem = player.createItem( static_cast< uint32_t >( itemIt.second ) );
      if( !pItem )
        return false;

      putSlot( tx, player, ident, container, itemIt.first, pItem );
    }
  }
  return true;
}

void HousingMgr::buildPresetEstate( Entity::Player& player, HousingZone& zone, uint8_t plotNum, uint32_t presetCatalogId )
{
  auto pLand = zone.getLand( plotNum );
  if( !pLand || pLand->getHouse() || !hasPermission( player, *pLand, 0 ) )
    return;
  const auto ident = pLand->getLandIdent();
  const auto name = "Estate #" + std::to_string( ident.landId + 1 );
  HousePtr house;
  if( !player.commitChange( [&]( Db::Transaction& tx )
  {
    tx.execute( Db::HOUSING_HOUSE_INS, pLand->getLandSetId(), name );
    const auto id = tx.lastInsertId();
    if( tx.execute( Db::HOUSING_LINK, id, Common::HouseStatus::PrivateEstate, Common::LandType::Private,
                    pLand->getLandSetId(), ident.landId, pLand->getOwnerId(), 0 ) != 1 )
      return false;
    house = make_House( id, pLand->getLandSetId(), ident, name, "" );
    return initHouseModels( tx, player, ident, presetCatalogId );
  } ) )
    return;

  pLand->setHouse( house );
  updateHouseModels( house );
  pLand->setStatus( Common::HouseStatus::PrivateEstate );
  pLand->setLandType( Common::LandType::Private );
  zone.sendLandUpdate( plotNum );
  Network::Util::Packet::sendActorControl( player, player.getId(), ActorControl::BuildPresetResponse, plotNum );

  auto& eventMgr = Common::Service< World::Manager::EventMgr >::ref();
  // start house built event
  // CmnDefHousingBuildHouse_00149
  eventMgr.eventStart( player, player.getId(), 0x000B0095, Event::EventHandler::EventType::Housing, 1, 1 );
  eventMgr.playScene( player, 0x000B0095, 0, static_cast< uint32_t >( SET_BASE | HIDE_HOTBAR ), { 1, plotNum } );

  player.setLandFlags( Common::LandFlagsSlot::Private, Common::HOUSING_LAND_STATUS::HOUSING_LAND_STATUS_BUILDHOUSE, ident );
  sendLandFlagsSlot( player, Common::LandFlagsSlot::Private );

  zone.registerEstateEntranceEObj( plotNum );
}

void HousingMgr::requestEstateRename( Entity::Player& player, const Common::LandIdent ident )
{
  auto& server = Common::Service< World::WorldServer >::ref();

  auto landSetId = toLandSetId( ident.territoryTypeId, ident.wardNum );
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
  auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );

  if( !hZone )
    return;

  auto land = hZone->getLand( static_cast< uint8_t >( ident.landId ) );
  if( !land )
    return;

  auto house = land->getHouse();
  if( !house )
    return;

  auto landRenamePacket = makeZonePacket< FFXIVIpcHousingHouseName >( player.getId() );

  landRenamePacket->data().LandId = ident;
  memcpy( &landRenamePacket->data().Name, house->getHouseName().c_str(), 20 );

  server.queueForPlayer( player.getCharacterId(), landRenamePacket );
}

void HousingMgr::requestEstateEditGreeting( Entity::Player& player, const Common::LandIdent ident )
{
  auto& server = Common::Service< World::WorldServer >::ref();

  auto landSetId = toLandSetId( ident.territoryTypeId, ident.wardNum );
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
  auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );

  if( !hZone )
    return;

  auto land = hZone->getLand( static_cast< uint8_t >( ident.landId ) );
  if( !land )
    return;

  auto house = land->getHouse();
  if( !house )
    return;

  auto estateGreetingPacket = makeZonePacket< FFXIVIpcHousingGreeting >( player.getId() );

  estateGreetingPacket->data().LandId = ident;
  memcpy( &estateGreetingPacket->data().Greeting, house->getHouseGreeting().c_str(), sizeof( estateGreetingPacket->data().Greeting ) );

  server.queueForPlayer( player.getCharacterId(), estateGreetingPacket );
}

void HousingMgr::updateEstateGreeting( Entity::Player& player, const Common::LandIdent ident, const std::string& greeting )
{
  auto landSetId = toLandSetId( ident.territoryTypeId, ident.wardNum );
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
  auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );

  if( !hZone )
    return;

  auto land = hZone->getLand( static_cast< uint8_t >( ident.landId ) );
  if( !land || !hasPermission( player, *land, 0 ) )
    return;

  auto house = land->getHouse();
  if( !house )
    return;

  house->setHouseGreeting( greeting );

  // Greeting updated.
  PlayerMgr::sendLogMessage( player, 3381 );
}

void HousingMgr::requestEstateEditGuestAccess( Entity::Player& player, const Common::LandIdent ident )
{
  auto& server = Common::Service< World::WorldServer >::ref();

  auto landSetId = toLandSetId( ident.territoryTypeId, ident.wardNum );
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
  auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );

  if( !hZone )
    return;

  auto land = hZone->getLand( ident.landId );
  if( !land || !hasPermission( player, *land, 0 ) )
    return;

  auto packet = makeZonePacket< FFXIVIpcHousingWelcome >( player.getId() );
  packet->data().LandId = ident;
  packet->data().Welcome = land->getSharing();

  server.queueForPlayer( player.getCharacterId(), packet );
}

Common::LandIdent HousingMgr::clientTriggerParamsToLandIdent( uint32_t param11, uint32_t param12, bool use16bits ) const
{
  Common::LandIdent ident{};
  ident.worldId = static_cast< int16_t >( param11 >> 16 );
  ident.territoryTypeId = static_cast< int16_t >( param11 & 0xFFFF );

  if( use16bits )
  {
    ident.wardNum = static_cast< int16_t >( param12 >> 16 );
    ident.landId = static_cast< int16_t >( param12 & 0xFFFF );
  }
  else
  {
    ident.wardNum = (param12 >> 8) & 0xFF;
    ident.landId = param12 & 0xFF;
  }

  return ident;
}

void HousingMgr::sendEstateInventory( Entity::Player& player, uint16_t inventoryType, uint8_t plotNum )
{
  Sapphire::LandPtr targetLand;
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );

  // plotNum will be 255 in the event that it's an internal zone
  // and we have to switch up our way of getting the LandPtr
  if( plotNum == 255 )
  {
    auto internalZone = std::dynamic_pointer_cast< Territory::Housing::HousingInteriorTerritory >( pZone );
    if( !internalZone )
      return;

    auto ident = internalZone->getLandIdent();

    auto landSetId = toLandSetId( ident.territoryTypeId, ident.wardNum );
    auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
    auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );

    if( !hZone )
      return;

    targetLand = hZone->getLand( static_cast< uint8_t >( ident.landId ) );
  }
  else
  {
    auto zone = std::dynamic_pointer_cast< HousingZone >( pZone );
    if( !zone )
      return;

    targetLand = zone->getLand( plotNum );
  }

  if( !targetLand || !hasPermission( player, *targetLand, 0 ) )
    return;

  auto& containers = getEstateInventory( targetLand->getLandIdent() );
  auto it = containers.find( inventoryType );
  if( it == containers.end() )
    return;

  auto& invMgr = Common::Service< Manager::InventoryMgr >::ref();
  invMgr.sendInventoryContainer( player, it->second );
}

const HousingMgr::LandSetLandCacheMap& HousingMgr::getLandCacheMap()
{
  return m_landCache;
}

HousingMgr::LandIdentToInventoryContainerMap& HousingMgr::getEstateInventories()
{
  return m_estateInventories;
}

HousingMgr::ContainerIdToContainerMap& HousingMgr::getEstateInventory( uint64_t ident )
{
  return m_estateInventories[ ident ];
}

HousingMgr::ContainerIdToContainerMap& HousingMgr::getEstateInventory( Sapphire::Common::LandIdent ident )
{
  auto u64ident = *reinterpret_cast< uint64_t* >( &ident );

  return getEstateInventory( u64ident );
}

void HousingMgr::updateHouseModels( HousePtr house )
{
  assert( house );

  auto& containers = getEstateInventory( house->getLandIdent() );

  auto extContainer = containers.find( static_cast< uint16_t >( Common::InventoryType::HousingExteriorAppearance ) );
  if( extContainer != containers.end() )
  {
    for( auto& item : extContainer->second->getItemMap() )
    {
      // in the Slot array, the first slot is actually the permit
      // but the models array starts from the 2nd entry of the enum
      // so we skip the first one, and then any subsequent entries is slotid - 1

      if( item.first == 0 )
        continue;
      auto slotId = static_cast< uint16_t >( item.first - 1 );

      house->setExteriorModel( static_cast< Common::HouseExteriorSlot >( slotId ),
                               getItemAdditionalData( item.second->getId() ), item.second->getStain() );
    }
  }
  else
  {
    Logger::error( "Plot {0} has an invalid inventory configuration for outdoor appearance.", house->getLandIdent().landId );
  }

  auto intContainer = containers.find( static_cast< uint16_t >( Common::InventoryType::HousingInteriorAppearance ) );
  if( intContainer != containers.end() )
  {
    for( auto& item : intContainer->second->getItemMap() )
    {
      house->setInteriorModel( static_cast< Common::HouseInteriorSlot >( item.first ), getItemAdditionalData( item.second->getId() ) );
    }
  }
  else
  {
    Logger::error( "Plot {0} has an invalid inventory configuration for indoor appearance.", house->getLandIdent().landId );
  }
}

uint32_t HousingMgr::getItemAdditionalData( uint32_t catalogId )
{
  auto& pExdData = Common::Service< Data::ExdData >::ref();
  auto info = pExdData.getRow< Excel::Item >( catalogId );
  return info->data().CategoryArg;
}

bool HousingMgr::isPlacedItemsInventory( Sapphire::Common::InventoryType type )
{
  return type == Common::HousingExteriorPlacedItems ||
         std::find( m_internalPlacedItemContainers.begin(), m_internalPlacedItemContainers.end(), type ) !=
             m_internalPlacedItemContainers.end();
}

bool HousingMgr::isOrdinaryFurnishing( uint32_t catalogId, bool outside )
{
  auto& exd = Common::Service< Data::ExdData >::ref();
  auto item = exd.getRow< Excel::Item >( catalogId );
  constexpr uint8_t housing = 14;
  if( !item || item->data().Category != housing )
  {
    return false;
  }

  const auto pattern = item->data().CategoryArg;
  if( outside )
  {
    constexpr uint8_t retainer = 7;
    auto yard = exd.getRow< Excel::HousingYardObject >( pattern );
    return yard && yard->data().Item == catalogId && yard->data().UseType != retainer;
  }

  constexpr uint8_t employee = 3;
  auto furniture = exd.getRow< Excel::HousingFurniture >( pattern );
  return furniture && furniture->data().Item == catalogId && furniture->data().UseType != employee;
}

bool HousingMgr::reqPlaceHousingItem( Entity::Player& player, uint16_t landId, uint16_t containerId, int16_t slotId,
                                      Common::Vector3 pos, float rotation )
{
  if( slotId < 0 || slotId > UINT8_MAX )
  {
    return false;
  }
  return depositItem( player, landId, containerId, static_cast< uint8_t >( slotId ), &pos, rotation );
}

void HousingMgr::reqPlaceItemInStore( Entity::Player& player, uint16_t landId, uint16_t containerId, uint8_t slotId )
{
  depositItem( player, landId, containerId, slotId, nullptr, 0 );
}

bool HousingMgr::depositItem( Entity::Player& player, uint16_t landId, uint16_t bag, uint8_t slot,
                              const Common::Vector3* position, float rotation )
{
  if( bag > Common::Bag3 || !player.isValidInventoryContainer( bag ) )
    return false;
  auto source = player.getItemAt( bag, slot );
  if( !source || source->getStackSize() != 1 )
    return false;

  auto& territories = Common::Service< TerritoryMgr >::ref();
  auto zone = territories.getTerritoryByGuId( player.getTerritoryId() );
  auto exterior = std::dynamic_pointer_cast< HousingZone >( zone );
  auto interior = std::dynamic_pointer_cast< Territory::Housing::HousingInteriorTerritory >( zone );
  LandPtr land;
  if( exterior )
    land = exterior->getLand( landId );
  else if( interior )
  {
    const auto ident = interior->getLandIdent();
    auto ward = std::dynamic_pointer_cast< HousingZone >(
      territories.getTerritoryByGuId( toLandSetId( ident.territoryTypeId, ident.wardNum ) ) );
    if( ward )
      land = ward->getLand( static_cast< uint8_t >( ident.landId ) );
  }
  if( !land || !hasPermission( player, *land, 0 ) )
    return false;

  if( position && ( land->getSize() > Common::HOUSE_SIZE_L || !isOrdinaryFurnishing( source->getId(), !interior ) ) )
  {
    return false;
  }

  const auto ident = interior ? interior->getLandIdent() : land->getLandIdent();
  Inventory::InventoryContainerPair dest;
  auto inside = position ? m_internalPlacedItemContainers : m_internalStoreroomContainers;
  if( interior && position )
  {
    // Small, medium and large houses have two, three and four pages respectively.
    inside.resize( 2 + land->getSize() );
  }
  auto container = getFreeEstateInventorySlot( ident, dest, exterior ?
      Inventory::InventoryTypeList{ position ? Common::HousingExteriorPlacedItems : Common::HousingExteriorStoreroom } : inside );
  if( !container )
  {
    PlayerMgr::sendUrgent( player, "The estate inventory is full." );
    return false;
  }

  auto item = Inventory::make_HousingItem( source->getUId(), source->getId() );
  static_cast< Item& >( *item ) = *source;
  if( !player.commitChange( [&]( Db::Transaction& tx )
  {
    if( player.dropInventoryItem( static_cast< Common::InventoryType >( bag ), slot ) != source )
      return false;
    putSlot( tx, player, ident, container, dest.second, item );
    if( position )
    {
      item->setPos( *position );
      item->setRot( rotation );
      tx.execute( Db::LAND_INV_UP_ITEMPOS, item->getUId(), position->x, position->y, position->z, rotation );
    }
    return true;
  } ) )
    return false;

  Common::Service< InventoryMgr >::ref().sendInventoryContainer( player, container );
  if( !position )
  {
    return true;
  }
  if( exterior )
    exterior->spawnYardObject( ident.landId, dest.second, *item );
  else
  {
    const auto index = std::find( inside.begin(), inside.end(), dest.first ) - inside.begin();
    interior->spawnHousingObject( static_cast< uint8_t >( index ), dest.second, dest.first, item );
  }
  return true;
}

Common::Furniture HousingMgr::getYardObjectForItem( Inventory::HousingItemPtr item ) const
{
  Common::Furniture obj {};

  obj.pos[ 0 ] = Common::Util::floatToUInt16( item->getPos().x );
  obj.pos[ 1 ] = Common::Util::floatToUInt16( item->getPos().y );
  obj.pos[ 2 ] = Common::Util::floatToUInt16( item->getPos().z );
  obj.dir = Common::Util::floatToUInt16Rot( item->getRot() );
  obj.patternId = item->getAdditionalData();

  return obj;
}

void HousingMgr::sendInternalEstateInventoryBatch( Entity::Player& player, bool storeroom )
{
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );

  auto zone = std::dynamic_pointer_cast< Territory::Housing::HousingInteriorTerritory >( pZone );
  if( !zone )
    return;

  // todo: perms check

  Inventory::InventoryTypeList containerIds;

  if( storeroom )
    containerIds = m_internalStoreroomContainers;
  else
    containerIds = m_internalPlacedItemContainers;

  auto& invMgr = Common::Service< InventoryMgr >::ref();
  auto& containers = getEstateInventory( zone->getLandIdent() );

  for( auto containerId : containerIds )
  {
    auto container = containers.find( containerId );
    if( container == containers.end() )
      break;

    invMgr.sendInventoryContainer( player, container->second );
  }
}

void HousingMgr::reqMoveHousingItem( Entity::Player& player, Common::LandIdent ident, uint8_t slot, Common::Vector3 pos, float rot )
{
  auto landSetId = toLandSetId( ident.territoryTypeId, ident.wardNum );

  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
  auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );
  auto land = hZone->getLand( static_cast< uint8_t >( ident.landId ) );

  if( !land || !hasPermission( player, *land, 0 ) )
    return;

  auto pZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );

  // todo: what happens when either of these fail? how does the server let the client know that the moment failed
  // as is, if it does fail, the client will be locked and unable to move any item until reentering the territory
  if( auto terri = std::dynamic_pointer_cast< Territory::Housing::HousingInteriorTerritory >( pZone ) )
  {
    moveInternalItem( player, ident, *terri, slot, pos, rot );
  }
  else if( auto terri = std::dynamic_pointer_cast< HousingZone >( pZone ) )
  {
    moveExternalItem( player, ident, slot, *terri, pos, rot );
  }
}

bool HousingMgr::moveInternalItem( Entity::Player& player, Common::LandIdent ident, Territory::Housing::HousingInteriorTerritory& terri, uint8_t slot,
                                   Common::Vector3 pos, float rot )
{
  auto& server = Common::Service< World::WorldServer >::ref();

  auto containerIdx = static_cast< uint16_t >( slot / 50 );
  auto slotIdx = slot % 50;

  uint16_t containerId = 0;
  try
  {
    containerId = m_internalPlacedItemContainers.at( containerIdx );
  }
  catch( const std::out_of_range& )
  {
    return false;
  }

  auto& containers = getEstateInventory( ident );

  auto it = containers.find( containerId );
  if( it == containers.end() )
    return false;

  auto container = it->second;

  auto item = std::dynamic_pointer_cast< Inventory::HousingItem >( container->getItem( static_cast< uint8_t >( slotIdx ) ) );
  if( !item )
    return false;

  moveFurnishing( *item, pos, rot );

  terri.updateHousingObjectPosition( player, slot, item->getPos(), static_cast< uint16_t >( item->getRot() ) );

  // send confirmation to player
  uint32_t param1 = static_cast< uint32_t >( ( ident.landId << 16 ) | containerId );

  Network::Util::Packet::sendActorControlSelf( player, player.getId(), ActorControl::HousingItemMoveConfirm, param1, slotIdx );

  return true;
}

bool HousingMgr::moveExternalItem( Entity::Player& player, Common::LandIdent ident, uint8_t slot, HousingZone& terri, Common::Vector3 pos, float rot )
{
  auto& server = Common::Service< World::WorldServer >::ref();

  auto land = terri.getLand( static_cast< uint8_t >( ident.landId ) );
  if( !land || !hasPermission( player, *land, 0 ) )
    return false;

  auto& containers = getEstateInventory( ident );
  auto it = containers.find( Common::InventoryType::HousingExteriorPlacedItems );
  if( it == containers.end() )
    return false;

  auto container = it->second;

  auto item = std::dynamic_pointer_cast< Inventory::HousingItem >( container->getItem( slot ) );
  if( !item )
    return false;

  moveFurnishing( *item, pos, rot );

  terri.updateYardObjectPos( player, slot, static_cast< uint16_t >( ident.landId ), *item );

  uint32_t param1 = static_cast< uint32_t >( ( ident.landId << 16 ) | Common::InventoryType::HousingExteriorPlacedItems );
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), ActorControl::HousingItemMoveConfirm, param1, slot );

  return true;
}

void HousingMgr::reqRemoveHousingItem( Entity::Player& player, uint16_t plot, uint16_t containerId, uint8_t slot, bool sendToStoreroom )
{
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );

  if( auto terri = std::dynamic_pointer_cast< Territory::Housing::HousingInteriorTerritory >( pZone ) )
  {
    auto ident = terri->getLandIdent();
    auto landSetId = toLandSetId( ident.territoryTypeId, ident.wardNum );

    auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
    auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );

    auto land = hZone->getLand( static_cast< uint8_t >( ident.landId ) );
    if( !land || !hasPermission( player, *land, 0 ) )
      return;

    removeInternalItem( player, *terri, containerId, slot, sendToStoreroom );
  }
  else if( auto terri = std::dynamic_pointer_cast< HousingZone >( pZone ) )
  {
    auto land = terri->getLand( static_cast< uint8_t >( plot ) );
    if( !land || !hasPermission( player, *land, 0 ) )
      return;

    auto containerType = static_cast< Common::InventoryType >( containerId );

    removeExternalItem( player, *terri, *land, containerType, slot, sendToStoreroom );
  }
}

bool HousingMgr::removeInternalItem( Entity::Player& player, Territory::Housing::HousingInteriorTerritory& terri, uint16_t containerId, uint16_t slotId,
                                     bool sendToStoreroom )
{
  auto& containers = getEstateInventory( terri.getLandIdent() );

  int8_t containerIdx = 0;

  if( isPlacedItemsInventory( static_cast< Common::InventoryType >( containerId ) ) )
  {
    for( auto cId : m_internalPlacedItemContainers )
    {
      if( containerId == cId )
        break;

      containerIdx++;
    }
  }
  else
    containerIdx = -1;

  if( containerIdx == -1 && std::find( m_internalStoreroomContainers.begin(), m_internalStoreroomContainers.end(),
                                      containerId ) == m_internalStoreroomContainers.end() )
    return false;
  auto it = containers.find( containerId );
  if( it == containers.end() || !withdrawItem( player, terri.getLandIdent(), it->second, slotId, sendToStoreroom, false ) )
    return false;

  if( containerIdx != -1 )
  {
    auto arraySlot = ( containerIdx * 50 ) + slotId;
    terri.removeHousingObject( static_cast< uint16_t >( arraySlot ) );
  }

  return true;
}

bool HousingMgr::removeExternalItem( Entity::Player& player, HousingZone& terri, Land& land, Common::InventoryType containerType, uint8_t slotId,
                                     bool sendToStoreroom )
{
  auto& containers = getEstateInventory( land.getLandIdent() );

  auto it = containers.find( containerType );
  if( it == containers.end() )
    return false;

  if( containerType != Common::HousingExteriorPlacedItems && containerType != Common::HousingExteriorStoreroom )
    return false;
  if( !withdrawItem( player, land.getLandIdent(), it->second, slotId, sendToStoreroom, true ) )
    return false;
  if( containerType == Common::HousingExteriorPlacedItems )
    terri.despawnYardObject( land.getLandIdent().landId, slotId );

  return true;
}

ItemContainerPtr HousingMgr::getFreeEstateInventorySlot( Common::LandIdent ident, Inventory::InventoryContainerPair& pair, Inventory::InventoryTypeList bagList )
{
  auto& estateContainers = getEstateInventory( ident );

  for( auto bag : bagList )
  {
    auto it = estateContainers.find( bag );
    if( it == estateContainers.end() )
      continue;

    auto container = it->second;

    auto freeSlot = container->getFreeSlot();

    if( freeSlot == -1 )
      continue;

    pair = std::make_pair( bag, freeSlot );
    return container;
  }

  return nullptr;
}

void HousingMgr::reqEstateExteriorRemodel( Entity::Player& player, uint16_t plot )
{
  auto& server = Common::Service< World::WorldServer >::ref();

  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );

  auto terri = std::dynamic_pointer_cast< HousingZone >( pZone );
  if( !terri )
    return;

  auto land = terri->getLand( static_cast< uint8_t >( plot ) );
  if( !land )
    return;

  if( !hasPermission( player, *land, 0 ) )
    return;

  auto& inv = getEstateInventory( land->getLandIdent() );
  auto it = inv.find( Common::InventoryType::HousingExteriorAppearance );
  if( it == inv.end() )
    return;

  auto& invMgr = Common::Service< InventoryMgr >::ref();

  invMgr.sendInventoryContainer( player, it->second );

  Network::Util::Packet::sendActorControlSelf( player, player.getId(), ActorControl::ShowEstateExternalAppearanceUI, plot );
}

void HousingMgr::reqEstateInteriorRemodel( Entity::Player& player )
{
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );

  auto& server = Common::Service< World::WorldServer >::ref();

  auto terri = std::dynamic_pointer_cast< Territory::Housing::HousingInteriorTerritory >( pZone );
  if( !terri )
    return;

  auto ident = terri->getLandIdent();
  auto landSetId = toLandSetId( ident.territoryTypeId, ident.wardNum );

  auto pTeri = teriMgr.getTerritoryByGuId( landSetId );
  auto hZone = std::dynamic_pointer_cast< HousingZone >( pTeri );

  auto land = hZone->getLand( static_cast< uint8_t >( ident.landId ) );

  if( !land )
    return;

  if( !hasPermission( player, *land, 0 ) )
    return;

  auto& inv = getEstateInventory( land->getLandIdent() );
  auto it = inv.find( Common::InventoryType::HousingInteriorAppearance );
  if( it == inv.end() )
    return;

  auto& invMgr = Common::Service< InventoryMgr >::ref();

  invMgr.sendInventoryContainer( player, it->second );

  Network::Util::Packet::sendActorControlSelf( player, player.getId(), ActorControl::ShowEstateInternalAppearanceUI );
}

bool HousingMgr::hasPermission( Entity::Player& player, Sapphire::Land& land, uint32_t permission )
{
  // todo: proper perms checks pls
  if( land.getOwnerId() == player.getCharacterId() )
    return true;

  // todo: check perms here

  return false;
}

bool HousingMgr::withdrawItem( Entity::Player& player, Common::LandIdent ident, ItemContainerPtr source,
                               uint16_t slot, bool toStore, bool exterior )
{
  auto item = source->getItem( slot );
  if( !item )
    return false;
  Inventory::InventoryContainerPair dest;
  ItemContainerPtr store;
  if( toStore )
  {
    if( !isPlacedItemsInventory( static_cast< Common::InventoryType >( source->getId() ) ) )
      return false;
    store = getFreeEstateInventorySlot( ident, dest, exterior ?
        Inventory::InventoryTypeList{ Common::HousingExteriorStoreroom } : m_internalStoreroomContainers );
    if( !store )
      return false;
  }
  else if( !player.getFreeInventoryContainerSlot( dest ) )
    return false;

  player.commitChange( [&]( Db::Transaction& tx )
  {
    clearSlot( tx, player, ident, source, slot, item );
    if( store )
      putSlot( tx, player, ident, store, dest.second, item );
    else
    {
      tx.execute( Db::LAND_INV_OWNER, player.getCharacterId(), item->getUId() );
      player.insertInventoryItem( dest.first, dest.second, item );
    }
    return true;
  } );
  auto& inventories = Common::Service< InventoryMgr >::ref();
  inventories.sendInventoryContainer( player, source );
  if( store )
    inventories.sendInventoryContainer( player, store );
  return true;
}

void HousingMgr::removeHouse( Entity::Player& player, uint16_t plot )
{
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );
  if( !pZone )
    return;
  auto terri = std::dynamic_pointer_cast< HousingZone >( pZone );
  if( !terri )
    return;

  auto& server = Common::Service< World::WorldServer >::ref();

  auto pLand = terri->getLand( plot );
  if( !pLand )
    return;

  // can't remove when you are not the owner
  // TODO: actually use permissions here for FC houses
  if( !hasPermission( player, *pLand, 0 ) )
  {
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), ActorControl::LogMsg, 3305 );
    return;
  }

  auto land = terri->getLand( static_cast< uint8_t >( plot ) );
  if( !land || !land->getHouse() )
    return;

  const auto ident = land->getLandIdent();
  auto& estate = getEstateInventory( ident );
  std::set< ItemContainerPtr > modified;
  if( !player.commitChange( [&]( Db::Transaction& tx )
  {
    const auto houseId = land->getHouse()->getId();
    if( tx.execute( Db::HOUSING_LINK, 0, Common::HouseStatus::Sold, land->getLandType(), land->getLandSetId(),
                    ident.landId, land->getOwnerId(), houseId ) != 1 )
      return false;

    for( auto type : { Common::HousingInteriorAppearance, Common::HousingExteriorAppearance } )
    {
      auto source = estate.at( type );
      while( !source->getItemMap().empty() )
      {
        const auto [ slot, item ] = *source->getItemMap().begin();
        Inventory::InventoryContainerPair dest;
        auto store = getFreeEstateInventorySlot( ident, dest, type == Common::HousingExteriorAppearance ?
            Inventory::InventoryTypeList{ Common::HousingExteriorStoreroom } : m_internalStoreroomContainers );
        if( !store )
          return false;
        clearSlot( tx, player, ident, source, slot, item );
        putSlot( tx, player, ident, store, dest.second, item );
        modified.insert( source );
        modified.insert( store );
      }
    }
    return tx.execute( Db::HOUSING_HOUSE_DEL, houseId ) == 1;
  } ) )
    return;

  land->setHouse( nullptr );
  land->setStatus( Common::HouseStatus::Sold );
  for( const auto& container : modified )
    Common::Service< InventoryMgr >::ref().sendInventoryContainer( player, container );
  terri->sendLandUpdate( plot );

  player.setLandFlags( Common::LandFlagsSlot::Private, Common::HOUSING_LAND_STATUS::HOUSING_LAND_STATUS_NOINIT, land->getLandIdent() );
  sendLandFlagsSlot( player, Common::LandFlagsSlot::Private );

  terri->removeEstateEntranceEObj( plot );
  return;
}

void HousingMgr::sendLandFlagsSlot( Entity::Player& player, Common::LandFlagsSlot slot )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto landFlags = makeZonePacket< FFXIVIpcCharaHousingLandData >( player.getId() );

  Common::LandType type;

  switch( slot )
  {
    case Common::LandFlagsSlot::Private:
      type = Common::LandType::Private;
      break;

    case Common::LandFlagsSlot::FreeCompany:
      type = Common::LandType::FreeCompany;
      break;

    default:
      // todo: other/unsupported land types
      return;
  }

  auto landData = player.getCharaLandData( slot );
  landFlags->data().Index = static_cast< uint32_t >( type );
  landFlags->data().LandData.landId = landData.landId;
  landFlags->data().LandData.landFlags = landData.landFlags;

  server.queueForPlayer( player.getCharacterId(), landFlags );
}

void HousingMgr::sendLandFlags( Entity::Player& player )
{
  if( Sapphire::LandPtr pLand = getLandByOwnerId( player.getCharacterId() ) )
  {
    uint32_t state = 0;
    if( pLand->getHouse() )
    {
      state |= Common::LandFlags::CHARA_HOUSING_LAND_DATA_FLAG_HOUSE;

      // todo: remove this, debug for now
      state |= Common::LandFlags::CHARA_HOUSING_LAND_DATA_FLAG_AETHERYTE;
    }

    player.setLandFlags( Common::LandFlagsSlot::Private, state, pLand->getLandIdent() );
  }

  auto landFlags = makeZonePacket< FFXIVIpcCharaHousing >( player.getId() );

  landFlags->data().FcLands = player.getCharaLandData( Common::LandFlagsSlot::FreeCompany );
  landFlags->data().CharaLands = player.getCharaLandData( Common::LandFlagsSlot::Private );

  auto& server = Common::Service< World::WorldServer >::ref();
  server.queueForPlayer( player.getCharacterId(), landFlags );
}