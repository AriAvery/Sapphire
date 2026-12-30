#include "Network/PacketWrappers/ZoneInventoryPackets.h"
#include "FreeCompany/FcBonuses.h"
#include "xiv_offline/Spiritbond.h"
#include "xiv_offline/Cactpot.h"
#include "xiv_offline/JumboCactpot.h"
#include <random>
#include <xiv_offline/OfflineMode.h>
#include <Common.h>
#include <Logging/Logger.h>

#include <algorithm>
#include <optional>
#include <set>

#include "Territory/Territory.h"

#include "Inventory/Crystal.h"
#include "Inventory/Item.h"
#include "Inventory/ItemContainer.h"

#include <Exd/ExdData.h>
#include <Database/DatabaseDef.h>

#include "Actor/Player.h"

#include <Network/CommonActorControl.h>
#include "Network/PacketWrappers/ActorControlPacket.h"
#include "Network/PacketWrappers/ActorControlSelfPacket.h"
#include "Network/PacketWrappers/ItemChangePackets.h"
#include "Network/PacketWrappers/GearSetPackets.h"
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Network/Util/PacketUtil.h>

#include "Manager/InventoryMgr.h"
#include "Manager/RegistrationGil.h"
#include "Manager/ItemMgr.h"
#include "Manager/PlayerMgr.h"
#include "Manager/MgrUtil.h"

#include <Service.h>

using namespace Sapphire;
using namespace Sapphire::Entity;
using namespace Sapphire::World;
using namespace Sapphire::Common;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::Network::ActorControl;


bool Player::isClassJobUnlocked( ClassJob classJob ) const
{
  auto pJob = Service< Data::ExdData >::ref().getRow< Excel::ClassJob >( static_cast< uint8_t >( classJob ) );
  if( !pJob )
    return false;

  const auto& job = pJob->data();
  if( job.WorkIndex < 0 || job.WorkIndex >= ARRSIZE_CLASSJOB || !m_classArray[ job.WorkIndex ] )
    return false;

  // A class and its jobs can share a work index, but each job has its own soul crystal.
  if( !job.JobCrystalItemId )
    return true;

  for( const auto type : { GearSet0, ArmorySoulCrystal, Bag0, Bag1, Bag2, Bag3 } )
  {
    auto it = m_storageMap.find( type );
    if( it == m_storageMap.end() || !it->second )
      continue;

    for( const auto& [ slot, pItem ] : it->second->getItemMap() )
    {
      if( pItem && pItem->getId() == job.JobCrystalItemId )
        return true;
    }
  }
  return false;
}

void Player::initInventory()
{
  const uint8_t inventorySize = 25;
  auto setupContainer = [ this ]( InventoryType type, uint8_t maxSize, const std::string& tableName,
                                  bool isMultiStorage, bool isPersistentStorage = true )
  { m_storageMap[ type ] = make_ItemContainer( type, maxSize, tableName, isMultiStorage, isPersistentStorage ); };

  // main bags
  setupContainer( Bag0, inventorySize, "charaiteminventory", true );
  setupContainer( Bag1, inventorySize, "charaiteminventory", true );
  setupContainer( Bag2, inventorySize, "charaiteminventory", true );
  setupContainer( Bag3, inventorySize, "charaiteminventory", true );

  // gear set
  setupContainer( GearSet0, SoulCrystal + 1, "charaitemgearset", true );

  // gil contianer
  setupContainer( Currency, 11, "charaiteminventory", true );

  setupContainer( Crystal, Inventory::CrystalSlotCount, "charaiteminventory", true );

  // armory weapons - 0
  setupContainer( ArmoryMain, inventorySize, "charaiteminventory", true );

  // armory offhand - 1
  setupContainer( ArmoryOff, inventorySize, "charaiteminventory", true );

  //armory head - 2
  setupContainer( ArmoryHead, inventorySize, "charaiteminventory", true );

  //armory body - 3
  setupContainer( ArmoryBody, inventorySize, "charaiteminventory", true );

  //armory hand - 4
  setupContainer( ArmoryHand, inventorySize, "charaiteminventory", true );

  //armory waist - 5
  setupContainer( ArmoryWaist, inventorySize, "charaiteminventory", true );

  //armory legs - 6
  setupContainer( ArmoryLegs, inventorySize, "charaiteminventory", true );

  //armory feet - 7
  setupContainer( ArmoryFeet, inventorySize, "charaiteminventory", true );

  //neck
  setupContainer( ArmoryNeck, inventorySize, "charaiteminventory", true );

  //earring
  setupContainer( ArmoryEar, inventorySize, "charaiteminventory", true );

  //wrist
  setupContainer( ArmoryWrist, inventorySize, "charaiteminventory", true );

  //armory rings - 11
  setupContainer( ArmoryRing, inventorySize, "charaiteminventory", true );

  //soul crystals - 13
  setupContainer( ArmorySoulCrystal, inventorySize, "charaiteminventory", true );

  // item hand in container
  // non-persistent container, will not save its contents
  setupContainer( HandIn, 10, "", true, false );

  loadInventory();
  rebuildEquipmentModels();
  calculateItemLevel();
}

void Player::equipWeapon( const Item& item )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();

  auto itemInfo = exdData.getRow< Excel::Item >( item.getId() );
  auto itemClassJob = itemInfo->data().Class;
  auto classJobInfo = exdData.getRow< Excel::ClassJob >( static_cast< uint32_t >( getClass() ) );
  auto currentParentClass = static_cast< ClassJob >( classJobInfo->data().MainClass );
  auto newClassJob = static_cast< ClassJob >( itemClassJob );

  if( ( isClassJobUnlocked( newClassJob ) ) && ( currentParentClass != newClassJob ) )
  {
    playerMgr().onClassJobChanged( *this, newClassJob );
  }
}

void Player::equipSoulCrystal( const Item& item )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();

  auto itemInfo = exdData.getRow< Excel::Item >( item.getId() );
  auto itemClassJob = itemInfo->data().Class;
  auto newClassJob = static_cast< ClassJob >( itemClassJob );

  if( isClassJobUnlocked( newClassJob ) )
    playerMgr().onClassJobChanged( *this, newClassJob );
}

namespace
{
  bool canProject( const Entity::Player& player, const Excel::Item& appearance )
  {
    const auto race = player.getRace();
    if( !race || race > std::size( appearance.ConditionRace ) || !appearance.ConditionRace[ race - 1 ] )
    {
      return false;
    }
    if( player.getGender() ? !appearance.ConditionFemale : !appearance.ConditionMale )
    {
      return false;
    }

    auto& exd = Service< Data::ExdData >::ref();
    const auto jobs = exd.getRow< Excel::ClassJobCategory >( appearance.CondClassJob );
    const auto job = static_cast< uint8_t >( player.getClass() );
    return jobs && job < std::size( jobs->data().ClassJob ) && jobs->data().ClassJob[ job ];
  }
}

void Player::rebuildEquipmentModels()
{
  m_invalidPatterns = 0;
  // An empty off-hand slot can still have a weapon model supplied by the
  // main hand (e.g. the left hora). Rebuild in slot order, even on login.
  std::fill_n( m_modelEquip, std::size( m_modelEquip ), 0 );
  m_modelMainWeapon = m_modelSubWeapon = 0;
  for( uint16_t slot = MainHand; slot <= SoulCrystal; ++slot )
    if( auto item = getItemAt( GearSet0, slot ) )
      updateModels( static_cast< GearSetSlot >( slot ), *item );
}

void Player::updateModels( GearSetSlot equipSlotId, const Sapphire::Item& item )
{
  uint64_t model = item.getModelId1();
  uint64_t model2 = item.getModelId2();
  uint64_t stain = item.getStain();

  // A projection belongs to the item, but its visibility depends on the wearer.
  if( item.getPattern() )
  {
    auto& exd = Service< Data::ExdData >::ref();
    const auto appearance = exd.getRow< Excel::Item >( item.getPattern() );
    if( appearance && canProject( *this, appearance->data() ) )
    {
      model = appearance->data().ModelId;
      model2 = appearance->data().SubModelId;
    }
    else
    {
      m_invalidPatterns |= uint16_t{ 1 } << equipSlotId;
    }
  }

  switch( equipSlotId )
  {
    case MainHand:
      m_modelMainWeapon = model | ( stain << 48 );
      m_modelSubWeapon = model2;

      if( m_modelSubWeapon > 0 )
        m_modelSubWeapon = m_modelSubWeapon | ( stain << 48 );

      break;

    case OffHand:
      m_modelSubWeapon = model | ( stain << 48 );
      break;

    // these have no model
    case SoulCrystal:
    case Waist:
      break;

    default: // any other slot
      auto modelSlot = equipSlotToModelSlot( equipSlotId );
      if( modelSlot == GearModelSlot::ModelInvalid )
        break;

      model = model | stain << 24;
      m_modelEquip[ static_cast< uint8_t >( modelSlot ) ] = static_cast< uint32_t >( model );
      break;

  }
}

Common::GearModelSlot Player::equipSlotToModelSlot( Common::GearSetSlot slot )
{
  switch( slot )
  {
    case MainHand:
    case OffHand:
    case Waist:
    case SoulCrystal:
    default:
      return GearModelSlot::ModelInvalid;
    case Head:
      return GearModelSlot::ModelHead;
    case Body:
      return GearModelSlot::ModelBody;
    case Hands:
      return GearModelSlot::ModelHands;
    case Legs:
      return GearModelSlot::ModelLegs;
    case Feet:
      return GearModelSlot::ModelFeet;
    case Neck:
      return GearModelSlot::ModelNeck;
    case Ear:
      return GearModelSlot::ModelEar;
    case Wrist:
      return GearModelSlot::ModelWrist;
    case Ring1:
      return GearModelSlot::ModelRing1;
    case Ring2:
      return GearModelSlot::ModelRing2;
  }
}

// equip an item
void Player::equipItem( Common::GearSetSlot equipSlotId, Item& item, bool sendUpdate )
{
  const auto previous = getClass();
  switch( equipSlotId )
  {
    case MainHand:
      equipWeapon( item );
      break;

    case SoulCrystal:
      equipSoulCrystal( item );
      break;

    default:
      break;
  }

  if( previous == getClass() )
  {
    refreshEquipment( sendUpdate );
  }
}

void Player::unequipItem( Common::GearSetSlot equipSlotId, Item& item, bool sendUpdate )
{
  const auto previous = getClass();
  if( equipSlotId == SoulCrystal && sendUpdate )
  {
    unequipSoulCrystal();
  }
  if( previous == getClass() )
  {
    refreshEquipment( sendUpdate );
  }
}

void Player::refreshEquipment( bool sendUpdate )
{
  rebuildEquipmentModels();
  calculateStats();
  calculateItemLevel();
  if( sendUpdate )
  {
    Network::Util::Packet::sendEquip( *this );
    Network::Util::Packet::sendBaseParams( *this );
    Network::Util::Packet::sendHudParam( *this );
  }
}

void Player::unequipSoulCrystal()
{
  auto& exdData = Common::Service< Sapphire::Data::ExdData >::ref();

  auto currentClassJob = exdData.getRow< Excel::ClassJob >( static_cast< uint32_t >( getClass() ) );
  auto parentClass = static_cast< ClassJob >( currentClassJob->data().MainClass );
  playerMgr().onClassJobChanged( *this, parentClass );
}

uint32_t Player::currencyTypeToItem( Common::CurrencyType type ) const
{
  switch( type )
  {
    case Common::CurrencyType::Gil:
      return 1;
    case Common::CurrencyType::StormSeal:
      return 20;
    case Common::CurrencyType::SerpentSeal:
      return 21;
    case Common::CurrencyType::FlameSeal:
      return 22;
    case Common::CurrencyType::TomestonePhilo:
      return 23;
    case Common::CurrencyType::TomestoneMytho:
      return 24;
    case Common::CurrencyType::WolfMark:
      return 25;
    case Common::CurrencyType::TomestoneSold:
      return 26;
    case Common::CurrencyType::AlliedSeal:
      return 27;
    case Common::CurrencyType::Mgp:
      return 29;
    case Common::CurrencyType::TomestonePoet:
      return 28;
    case Common::CurrencyType::TomestoneLaw:
      return 30;
    case Common::CurrencyType::TomestoneEso:
      return 31;
    case Common::CurrencyType::TomestoneLore:
      return 32;
    default:
      return 0;
  }
}

// TODO: these next functions are so similar that they could likely be simplified
namespace
{
  void sendItemChange( Entity::Player& player, uint16_t storage, uint16_t slot, const Sapphire::Item& item, bool newSlot = false )
  {
    ItemChangePackets packets( player.getId(), player.getNextInventorySequence(), storage, slot, item, newSlot );
    const auto recipient = player.getCharacterId();
    server().queueForPlayer( recipient, packets.contents );
    if( packets.create )
      server().queueForPlayer( recipient, packets.create );
    server().queueForPlayer( recipient, packets.update );
    server().queueForPlayer( recipient, packets.batch );
  }
}// namespace

void Manager::syncRegistrationGil( Entity::Player& player, uint32_t amount )
{
  auto currItem = player.getItemAt( Common::InventoryType::Currency, 0 );
  if( !currItem )
    return;

  currItem->setStackSize( amount );
  sendItemChange( player, Common::InventoryType::Currency, 0, *currItem );
}

namespace Sapphire::World::JumboCactpot
{
  bool load( Entity::Player& player, Ticket& ticket, uint32_t countDraw )
  {
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

    auto stmt = db.getPreparedStatement( Db::JUMBO_SEL );
    stmt->setUInt( 1, countDraw );
    stmt->setUInt( 2, countDraw );
    stmt->setUInt64( 3, player.getCharacterId() );

    auto res = db.query( stmt );
    if( !res || !res->next() )
      return false;

    ticket.draw = res->getUInt( 1 );
    ticket.number = res->getUInt( 2 );
    ticket.winning = res->getUInt( 3 );
    ticket.previousDraw = res->getUInt( 4 );
    ticket.previousNumber = res->getUInt( 5 );
    ticket.previousWinning = res->getUInt( 6 );
    ticket.claimedDraw = res->getUInt( 7 );
    ticket.sold = res->getUInt( 8 );
    return ticket.valid();
  }

  bool save( Entity::Player& player, const Ticket& ticket, uint32_t newBalance )
  {
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

    // single synchronous prepared statement: ticket + MGP (container_9) update is atomic
    auto stmt = db.getPreparedStatement( Db::JUMBO_UP );
    stmt->setUInt( 1, ticket.draw );
    stmt->setUInt( 2, ticket.number );
    stmt->setUInt( 3, ticket.winning );
    stmt->setUInt( 4, ticket.previousDraw );
    stmt->setUInt( 5, ticket.previousNumber );
    stmt->setUInt( 6, ticket.previousWinning );
    stmt->setUInt( 7, ticket.claimedDraw );
    stmt->setUInt( 8, newBalance );
    stmt->setUInt64( 9, player.getCharacterId() );

    auto mgpItem = player.getItemAt( Common::InventoryType::Currency, 9 );
    if( !mgpItem || !db.directExecuteTransaction( { stmt } ) )
      return false;

    if( mgpItem->getStackSize() == newBalance )
      return true;
    mgpItem->setStackSize( newBalance );
    sendItemChange( player, Common::InventoryType::Currency, 9, *mgpItem );
    return true;
  }
}

namespace Sapphire::World::JumboCactpot
{
  std::vector< Winner > history( uint32_t elapsed )
  {
    std::vector< Winner > winners;

    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

    auto stmt = db.getPreparedStatement( Db::JUMBO_HISTORY );
    stmt->setUInt( 1, elapsed );

    auto res = db.query( stmt );
    if( !res )
      return winners;

    while( res->next() )
    {
      Winner winner{ res->getUInt( 1 ), res->getUInt( 2 ), res->getString( 3 ) };
      if( winner.draw && winner.draw <= elapsed && winner.winning <= 9999 && !winner.name.empty() )
        winners.push_back( std::move( winner ) );
    }
    return winners;
  }

  bool getWinner( uint32_t draw, uint32_t& out )
  {
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

    // draw the winning number for this draw id (0..9999)
    static std::mt19937 rng{ std::random_device{}() };
    std::uniform_int_distribution< uint32_t > dist( 0, 9999 );
    const uint32_t winning = dist( rng );

    // create the row if it does not exist yet; first caller for this draw decides the winner
    auto insStmt = db.getPreparedStatement( Db::JUMBO_CREATE );
    insStmt->setUInt( 1, draw );
    insStmt->setUInt( 2, winning );

    // Resolve outstanding ticket weeks skipped while the offline world slept.
    auto catchStmt = db.getPreparedStatement( Db::JUMBO_CATCHUP );
    catchStmt->setUInt( 1, draw );
    auto archStmt = db.getPreparedStatement( Db::JUMBO_ARCHIVE );
    archStmt->setUInt( 1, draw );

    if( !db.directExecuteTransaction( { insStmt, catchStmt, archStmt } ) )
      return false;

    // fetch the authoritative winning number (may be from a previous insert)
    auto selStmt = db.getPreparedStatement( Db::JUMBO_RESULT );
    selStmt->setUInt( 1, draw );

    auto res = db.query( selStmt );
    if( !res || !res->next() )
      return false;

    out = res->getUInt( 1 );
    return out <= 9999;
  }
}

namespace Sapphire::World::Cactpot
{
  bool load( Entity::Player& player, Ticket& ticket )
  {
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

    auto stmt = db.getPreparedStatement( Db::CACTPOT_SEL );
    stmt->setUInt64( 1, player.getCharacterId() );

    auto res = db.query( stmt );
    if( !res || !res->next() )
      return false;

    ticket.day = res->getUInt( 1 );
    ticket.used = res->getUInt( 2 );
    ticket.board = res->getUInt( 3 );
    ticket.mask = res->getUInt( 4 );
    return ticket.valid();
  }

  bool save( Entity::Player& player, const Ticket& ticket, uint32_t newBalance )
  {
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

    // single synchronous prepared statement: ticket + MGP (container_9) update is atomic
    auto stmt = db.getPreparedStatement( Db::CACTPOT_UP );
    stmt->setUInt( 1, ticket.day );
    stmt->setUInt( 2, ticket.used );
    stmt->setUInt( 3, ticket.board );
    stmt->setUInt( 4, ticket.mask );
    stmt->setUInt( 5, newBalance );
    stmt->setUInt64( 6, player.getCharacterId() );

    auto mgpItem = player.getItemAt( Common::InventoryType::Currency, 9 );
    if( !mgpItem || !db.directExecuteTransaction( { stmt } ) )
      return false;

    if( mgpItem->getStackSize() == newBalance )
      return true;
    mgpItem->setStackSize( newBalance );
    sendItemChange( player, Common::InventoryType::Currency, 9, *mgpItem );
    return true;
  }
}

// Offline progression bonds gear on kills, gathers and crafts. The rate
// scales down as the item level outranks the content level, and scales up
// with HQ gear, melded materia and spiritbond bonuses.
void Player::gainSpiritbond( World::Spiritbond::Activity source, unsigned contentLevel, unsigned partySize )
{
  if( !Common::isOfflineSession() || !isConnected() )
    return;
  const auto flat = static_cast< unsigned >( std::clamp(
    getStatValue( Common::BaseParam::IncreasedSpiritbondGain ) +
    getModifier( Common::ParamModifier::IncreasedSpiritbondGain ), 0.f, 100.f ) ) +
                    World::FcBonuses::value( *this, World::FcBonuses::Spiritbond );

  constexpr unsigned fullSpiritbond = 10000;
  bool newlyBound = false;
  bool materiaReady = false;
  for( uint16_t slot = 0; slot < Common::SoulCrystal; ++slot )
  {
    auto piece = getItemAt( Common::GearSet0, slot );
    if( !piece || !piece->getDurability() || !piece->getItemLevel() )
      continue;

    const auto spiritbond = piece->getSpiritbond();
    if( spiritbond >= fullSpiritbond )
      continue;

    unsigned melds = 0;
    for( const auto& meld : piece->materia )
      if( meld.type )
        ++melds;

    const auto amount = World::Spiritbond::gain( source, piece->getItemLevel(), contentLevel,
                                                 piece->isHq(), melds, flat, partySize );
    if( !amount )
      continue;

    const auto updated = std::min( fullSpiritbond, static_cast< unsigned >( spiritbond ) + amount );
    piece->setSpiritbond( static_cast< uint16_t >( updated ) );
    newlyBound |= spiritbond == 0;
    materiaReady |= updated == fullSpiritbond;
    writeItem( piece );
    sendItemChange( *this, Common::GearSet0, slot, *piece );
  }

  if( newlyBound )
  {
    Network::Util::Packet::sendActorControlSelf( *this, getId(), PlaySoulbindEffect );
  }
  if( materiaReady )
  {
    Network::Util::Packet::sendActorControl( getInRangePlayerIds( true ), getId(), PlayMateriaReadyEffect );
  }
}

uint32_t Player::addEarnedCurrency( Common::CurrencyType type, uint32_t amount, uint32_t cap )
{
  if( !amount )
    return 0;

  namespace FcBonuses = World::FcBonuses;
  using Family = FcBonuses::Family;
  std::optional< Family > family;
  switch( type )
  {
    case Common::CurrencyType::WolfMark:
      family = Family::WolfMarks;
      break;
    case Common::CurrencyType::Mgp:
      family = Family::Mgp;
      break;
    case Common::CurrencyType::StormSeal:
    case Common::CurrencyType::SerpentSeal:
    case Common::CurrencyType::FlameSeal:
      family = Family::Seals;
      break;
    default:
      break;
  }

  const auto before = getCurrency( type );
  if( before >= cap )
    return 0;

  const auto total = family ? FcBonuses::increase( amount, FcBonuses::value( *this, *family ) ) : amount;
  addCurrency( type, std::min( total, cap - before ) );
  const auto after = getCurrency( type );
  return after > before ? after - before : 0;
}

void Player::addCurrency( CurrencyType type, uint32_t amount )
{
  auto slot = static_cast< uint8_t >( static_cast< uint8_t >( type ) - 1 );
  auto currItem = m_storageMap[ Currency ]->getItem( slot );

  if( !currItem )
  {
    currItem = createItem( currencyTypeToItem( type ), amount );
    if( !currItem )
      return;
    m_storageMap[ Currency ]->setItem( slot, currItem );
  }
  else
  {
    const auto current = currItem->getStackSize();
    const auto maximum = currItem->getMaxStackSize();
    if( current >= maximum )
      return;
    currItem->setStackSize( current + std::min( amount, maximum - current ) );
  }

  writeCurrencyItem( type );

  updateContainer( Currency, slot, currItem );

  sendItemChange( *this, Currency, slot, *currItem );
}

void Player::removeCurrency( Common::CurrencyType type, uint32_t amount )
{

  const auto slot = static_cast< uint8_t >( type ) - 1;
  auto currItem = m_storageMap[ Currency ]->getItem( slot );

  if( !currItem )
    return;

  uint32_t currentAmount = currItem->getStackSize();
  if( amount > currentAmount )
    currItem->setStackSize( 0 );
  else
    currItem->setStackSize( currentAmount - amount );
  writeCurrencyItem( type );

  sendItemChange( *this, Currency, slot, *currItem );
}


namespace
{
  void sendCrystalUpdate( Entity::Player& player, const Sapphire::Item& item )
  {
    sendItemChange( player, Crystal, Inventory::crystalSlot( item.getId() ), item );
  }
}// namespace

void Player::addCrystal( Common::CrystalType type, uint32_t amount )
{
  const auto catalogId = Inventory::crystalItemId( type );
  if( Inventory::isCrystal( catalogId ) )
    addItem( catalogId, amount );
}

void Player::removeCrystal( Common::CrystalType type, uint32_t amount )
{
  const auto catalogId = Inventory::crystalItemId( type );
  if( !amount || !Inventory::isCrystal( catalogId ) )
    return;

  auto pItem = getItemAt( Crystal, Inventory::crystalSlot( catalogId ) );
  if( !pItem || pItem->getId() != catalogId )
    return;

  const auto count = pItem->getStackSize();
  pItem->setStackSize( count - std::min( count, amount ) );
  writeItem( pItem );
  sendCrystalUpdate( *this, *pItem );
}

void Player::sendInventory()
{
  auto& invMgr = Common::Service< Manager::InventoryMgr >::ref();

  for( auto& it : m_storageMap )
  {
    if( it.first != HandIn )
      invMgr.sendInventoryContainer( *this, it.second );
  }

  // The client creates HandIn after the inventory snapshot. It is not a saved bag.
  ZoneInventoryPackets packets( getId(), getNextInventorySequence() );
  auto& world = Common::Service< World::WorldServer >::ref();
  world.queueForPlayer( getCharacterId(), packets.message );
  world.queueForPlayer( getCharacterId(), packets.handIn );
  world.queueForPlayer( getCharacterId(), packets.equipment );
  world.queueForPlayer( getCharacterId(), packets.batch );
}

void Player::sendGearInventory()
{
  auto& invMgr = Common::Service< Manager::InventoryMgr >::ref();

  invMgr.sendInventoryContainer( *this, m_storageMap[ GearSet0 ] );
}

Player::InvSlotPairVec Player::getSlotsOfItemsInInventory( uint32_t catalogId )
{
  InvSlotPairVec outVec;
  if( Inventory::isCrystal( catalogId ) )
  {
    const auto slot = Inventory::crystalSlot( catalogId );
    auto pItem = getItemAt( Crystal, slot );
    if( pItem && pItem->getId() == catalogId && pItem->getStackSize() )
      outVec.emplace_back( Crystal, static_cast< int8_t >( slot ) );
    return outVec;
  }

  for( auto i : { Bag0, Bag1, Bag2, Bag3 } )
  {
    auto inv = m_storageMap[ i ];
    for( const auto& item : inv->getItemMap() )
    {
      if( item.second && item.second->getId() == catalogId )
        outVec.push_back( std::make_pair( i, static_cast< int8_t >( item.first ) ) );
    }
  }
  return outVec;
}

Player::InvSlotPair Player::getFreeBagSlot()
{
  for( auto i : { Bag0, Bag1, Bag2, Bag3 } )
  {
    auto freeSlot = static_cast< int8_t >( m_storageMap[ i ]->getFreeSlot() );

    if( freeSlot != -1 )
      return std::make_pair( i, freeSlot );
  }
  // no room in inventory
  return std::make_pair( 0, -1 );
}

Player::InvSlotPair Player::getFreeContainerSlot( uint32_t containerId )
{
  auto freeSlot = static_cast< int8_t >( m_storageMap[ containerId ]->getFreeSlot() );

  if( freeSlot != -1 )
      return std::make_pair( containerId, freeSlot );

  // no room in inventory
  return std::make_pair( 0, -1 );
}

ItemPtr Player::getItemAt( uint16_t containerId, uint16_t slotId )
{
  auto it = m_storageMap.find( containerId );
  if( it == m_storageMap.end() || !it->second )
    return nullptr;
  
  return it->second->getItem( slotId );
}

bool Player::isValidInventoryContainer( uint16_t containerId ) const
{
  const auto it = m_storageMap.find( containerId );
  return it != m_storageMap.end() && it->second != nullptr;
}


uint32_t Player::getCurrency( CurrencyType type )
{

  auto currItem = m_storageMap[ Currency ]->getItem( static_cast< uint8_t >( type ) - 1 );

  if( !currItem )
    return 0;

  return currItem->getStackSize();

}

uint32_t Player::getCrystal( CrystalType type )
{
  const auto catalogId = Inventory::crystalItemId( type );
  if( !Inventory::isCrystal( catalogId ) )
    return 0;

  auto pItem = getItemAt( Crystal, Inventory::crystalSlot( catalogId ) );
  return pItem && pItem->getId() == catalogId ? pItem->getStackSize() : 0;
}

void Player::writeInventory( InventoryType type )
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

  auto storage = m_storageMap[ type ];

  if( !storage->isPersistentStorage() )
    return;

  std::string query = "UPDATE " + storage->getTableName() + " SET ";

  for( int32_t i = 0; i < storage->getMaxSize(); i++ )
  {
    auto currItem = storage->getItem( i );

    if( i > 0 )
      query += ", ";

    query += "container_" + std::to_string( i ) + " = " + std::to_string(  currItem ? currItem->getUId() : 0 );
  }

  query += " WHERE CharacterId = " + std::to_string( getCharacterId() );

  if( storage->isMultiStorage() )
    query += " AND storageId = " + std::to_string( static_cast< uint16_t >( type ) );

  // Keep successive snapshots of the same bag in order when multiple rewards arrive.
  db.directExecute( query );
}

void Player::writeItem( ItemPtr pItem ) const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmt = db.getPreparedStatement( Db::CHARA_ITEMGLOBAL_UP );

  // todo: add more fields
  stmt->setInt( 1, pItem->getStackSize() );
  stmt->setInt( 2, pItem->getDurability() );
  stmt->setInt( 3, pItem->getStain() );
  stmt->setInt( 4, pItem->getPattern() );
  stmt->setInt( 5, pItem->getSpiritbond() );

  for( size_t i = 0; i < pItem->materia.size(); ++i )
    stmt->setUInt( 6 + i, pItem->materia[ i ].packed() );
  stmt->setInt64( 11, pItem->getUId() );

  db.directExecute( stmt );
}

void Player::writeCurrencyItem( CurrencyType type )
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

  auto money = m_storageMap[ Currency ]->getItem( static_cast< uint16_t >( type ) - 1 )->getStackSize();

  std::string query = fmt::format(
    "UPDATE charaitemcurrency SET container_{0} = {1} WHERE CharacterId = {2};",
    std::to_string( static_cast< int16_t >( type ) - 1 ), std::to_string( money ), std::to_string( getCharacterId() ) );

  db.execute( query );
}

void Player::deleteItemDb( ItemPtr item ) const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmt = db.getPreparedStatement( Db::CHARA_ITEMGLOBAL_DELETE );

  stmt->setInt64( 1, item->getUId() );

  db.directExecute( stmt );
}


bool Player::isObtainable( uint32_t catalogId, uint8_t quantity )
{
  return canReceiveItems( { { catalogId, quantity } } );
}

// Reserve capacity for a complete set of normal quality rewards before changing any stacks.
bool Player::canReceiveItems( const std::map< uint32_t, uint32_t >& items )
{
  auto& exd = Common::Service< Data::ExdData >::ref();
  std::map< uint16_t, uint32_t > available;
  auto freeSlots = [ this ]( uint16_t container ) -> uint32_t {
    if( !isValidInventoryContainer( container ) )
      return 0;
    const auto& storage = m_storageMap.at( container );
    return storage->getMaxSize() - storage->getEntryCount();
  };
  uint32_t bags = 0;
  for( auto bag : { Bag0, Bag1, Bag2, Bag3 } )
    bags += freeSlots( bag );

  for( const auto& [ id, quantity ] : items )
  {
    auto pItem = exd.getRow< Excel::Item >( id );
    if( !pItem || !quantity || !pItem->data().StackMax )
      return false;
    const auto& data = pItem->data();
    const uint32_t capacity = data.StackMax;
    if( Inventory::isCrystal( id ) )
    {
      auto pStack = getItemAt( Crystal, Inventory::crystalSlot( id ) );
      if( !isValidInventoryContainer( Crystal ) || quantity > capacity ||
          ( pStack && ( pStack->getId() != id || pStack->getStackSize() > capacity - quantity ) ) )
        return false;
      continue;
    }
    if( !data.EquipLevel || !isValidInventoryContainer( Bag0 ) )
      return false;

    auto remaining = quantity;
    if( capacity > 1 )
    {
      for( const auto& [ bag, slot ] : getSlotsOfItemsInInventory( id ) )
      {
        const auto pStack = getItemAt( bag, slot );
        if( !pStack->isHq() && pStack->getStackSize() < capacity )
          remaining -= std::min( remaining, capacity - pStack->getStackSize() );
      }
    }
    uint32_t slots = remaining / capacity + ( remaining % capacity != 0 );
    const auto armory = ItemMgr::getCharaEquipSlotCategoryToArmoryId( data.Slot );
    if( armory && ( getConfigFlags() & StoreNewItemsInArmouryChest ) )
    {
      auto& free = available.try_emplace( armory, freeSlots( armory ) ).first->second;
      const auto used = std::min( slots, free );
      free -= used;
      slots -= used;
    }
    if( slots > bags )
      return false;
    bags -= slots;
  }
  return true;
}


ItemPtr Player::addItem( uint32_t catalogId, uint32_t quantity, bool isHq, bool silent, bool canMerge, const Item* soldEquipment )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto itemInfo = exdData.getRow< Excel::Item >( catalogId );

  if( !itemInfo || !quantity )
    return nullptr;

  if( Inventory::isCrystal( catalogId ) )
  {
    const auto slot = Inventory::crystalSlot( catalogId );
    auto pItem = getItemAt( Crystal, slot );
    const auto capacity = itemInfo->data().StackMax;
    if( !canMerge || quantity > capacity )
      return nullptr;

    if( pItem )
    {
      if( pItem->getId() != catalogId || pItem->getStackSize() > capacity - quantity )
        return nullptr;

      pItem->setStackSize( pItem->getStackSize() + quantity );
      writeItem( pItem );
    }
    else
    {
      pItem = createItem( catalogId, quantity );
      if( !pItem )
        return nullptr;
      updateContainer( Crystal, slot, pItem );
    }

    if( !silent )
    {
      sendCrystalUpdate( *this, *pItem );
      server().queueForPlayer( getCharacterId(), makeActorControlSelf( getId(), ItemObtainIcon, catalogId, quantity ) );
    }
    return pItem;
  }

  if( !itemInfo->data().EquipLevel )
    return nullptr;

  quantity = std::min< uint32_t >( quantity, itemInfo->data().StackMax );

  // used for item obtain notification
  uint32_t originalQuantity = quantity;

  std::pair< uint16_t, uint16_t > freeBagSlot;
  bool foundFreeSlot = false;

  std::vector< uint16_t > bags = { Bag0, Bag1, Bag2, Bag3 };

  if( getConfigFlags() & StoreNewItemsInArmouryChest )
  {
    const auto armory = ItemMgr::getCharaEquipSlotCategoryToArmoryId( itemInfo->data().Slot );
    if( armory )
      bags.insert( bags.begin(), armory );
  }

  for( auto bag : bags )
  {
    auto storage = m_storageMap[ bag ];

    for( uint16_t slot = 0; slot < storage->getMaxSize(); slot++ )
    {
      if( !canMerge && foundFreeSlot )
        break;

      auto item = storage->getItem( slot );

      // add any items that are stackable
      if( canMerge && item && item->getMaxStackSize() > 0 && item->getId() == catalogId )
      {
        uint32_t count = item->getStackSize();
        uint32_t maxStack = item->getMaxStackSize();

        // if slot is full, skip it
        if( count >= maxStack )
          continue;

        // check slot is same quality
        if( item->isHq() != isHq )
          continue;

        // update stack
        uint32_t newStackSize = count + quantity;
        if( newStackSize > maxStack )
        {
          quantity = newStackSize - maxStack;
          newStackSize = maxStack;
        }
        else
          quantity = 0;

        item->setStackSize( newStackSize );
        writeItem( item );

        if( !silent )
          sendItemChange( *this, bag, slot, *item );

        // return existing stack if we have no overflow - items fit into a preexisting stack
        if( quantity == 0 )
        {
          if( !silent )
            server().queueForPlayer( getCharacterId(), makeActorControlSelf( getId(), ItemObtainIcon, catalogId, originalQuantity ) );
          return item;
        }

      }
      else if( !item && !foundFreeSlot )
      {
        freeBagSlot = { bag, slot };
        foundFreeSlot = true;
      }
    }
  }

  // couldn't find a free slot and we still have some quantity of items left, shits fucked
  if( !foundFreeSlot )
    return nullptr;

  auto item = createItem( catalogId, quantity, isHq );
  if( !item )
    return nullptr;
  if( soldEquipment && soldEquipment->getId() == catalogId && item->getMaxStackSize() == 1 )
  {
    // Keep the new database identity but restore the original gear before the first slot update.
    item->setDurability( soldEquipment->getDurability() );
    item->setSpiritbond( soldEquipment->getSpiritbond() );
    item->setStain( soldEquipment->getStain() );
    item->setPattern( soldEquipment->getPattern() );
    item->setReservedFlag( soldEquipment->getReservedFlag() );
    item->materia = soldEquipment->materia;
    writeItem( item );
  }

  auto storage = m_storageMap[ freeBagSlot.first ];
  storage->setItem( freeBagSlot.second, item );

  writeInventory( static_cast< InventoryType >( freeBagSlot.first ) );

  if( !silent )
  {
    sendItemChange( *this, freeBagSlot.first, freeBagSlot.second, *item, true );
    server().queueForPlayer( getCharacterId(), makeActorControlSelf( getId(), ItemObtainIcon, catalogId, originalQuantity ) );
  }

  return item;
}

bool Player::removeItem( uint32_t catalogId, uint32_t quantity, bool isHq )
{
  if( Inventory::isCrystal( catalogId ) )
  {
    const auto type = Inventory::crystalType( catalogId );
    if( isHq || getCrystal( type ) < quantity )
      return false;

    removeCrystal( type, quantity );
    return true;
  }

  std::vector< uint16_t > bags = { Bag0, Bag1, Bag2, Bag3 };

  for( auto bag : bags )
  {
    auto storage = m_storageMap[ bag ];

    for( uint16_t slot = 0; slot < storage->getMaxSize(); slot++ )
    {
      if( quantity == 0 )
        break;

      auto item = storage->getItem( slot );

      // remove any matching items
      if( item && item->getId() == catalogId )
      {
        uint32_t count = item->getStackSize();
        uint32_t maxStack = item->getMaxStackSize();

        // check slot is same quality
        if( item->isHq() != isHq )
          continue;

        // update stack
        int32_t newStackSize = count - quantity;
        if( newStackSize <= 0 )
        {
          quantity = std::abs( newStackSize );
          discardItem( bag, slot );
        }
        else
        {
          quantity = 0;
          item->setStackSize( newStackSize );
          
          insertInventoryItem( static_cast< Sapphire::Common::InventoryType >( bag ), slot, item );

          writeItem( item );          
        }
      }
    }
  }

  return quantity == 0;
}

namespace
{
  bool fitsArmouryTab( const Sapphire::Item& item, uint16_t storage )
  {
    return !ItemMgr::isArmory( storage ) || ItemMgr::getCharaEquipSlotCategoryToArmoryId( item.getSlot() ) == storage;
  }

  bool canEquip( Entity::Player& player, const Sapphire::Item& item, uint16_t slot, ClassJob destination )
  {
    static constexpr uint16_t armory[] = {
      ArmoryMain, ArmoryOff, ArmoryHead, ArmoryBody, ArmoryHand, ArmoryWaist, ArmoryLegs,
      ArmoryFeet, ArmoryEar, ArmoryNeck, ArmoryWrist, ArmoryRing, ArmoryRing, ArmorySoulCrystal
    };
    if( slot >= std::size( armory ) ||
        ( ItemMgr::getCharaEquipSlotCategoryToArmoryId( item.getSlot() ) != armory[ slot ] &&
          !( slot == OffHand && item.getSlot() == MainOrOffHand ) ) )
      return false;

    auto& exd = Common::Service< Data::ExdData >::ref();
    auto pItem = exd.getRow< Excel::Item >( item.getId() );
    if( !pItem )
      return false;
    const auto& data = pItem->data();
    const auto job = static_cast< uint8_t >( destination );
    if( slot == MainHand || slot == SoulCrystal )
    {
      auto pClass = exd.getRow< Excel::ClassJob >( data.Class );
      if( !pClass || !data.Class || pClass->data().WorkIndex < 0 || pClass->data().WorkIndex >= Common::ARRSIZE_CLASSJOB )
        return false;
      if( slot == SoulCrystal )
      {
        auto pCurrent = exd.getRow< Excel::ClassJob >( job );
        if( !pCurrent || pCurrent->data().MainClass != pClass->data().MainClass ||
            pClass->data().JobCrystalItemId != item.getId() )
          return false;
      }
      return player.getLevelForClass( static_cast< ClassJob >( data.Class ) ) >= data.EquipLevel;
    }
    auto pCategory = exd.getRow< Excel::ClassJobCategory >( data.CondClassJob );
    return pCategory && job < std::size( pCategory->data().ClassJob ) && pCategory->data().ClassJob[ job ] &&
           player.getLevelForClass( destination ) >= data.EquipLevel;
  }
}// namespace

bool Player::applyGearSet( uint32_t contextId, const uint16_t ( &storage )[ SoulCrystal + 1 ],
                           const int16_t ( &indices )[ SoulCrystal + 1 ] )
{
  // Resolve every source against the original inventory. In particular,
  // both ring slots can refer to items that are already equipped.
  std::array< ItemPtr, SoulCrystal + 1 > desired{};
  GearSetChanges changes;
  std::set< InvSlotPair > sources;
  for( uint16_t slot = MainHand; slot <= SoulCrystal; ++slot )
  {
    const auto tab = storage[ slot ];
    const auto index = indices[ slot ];
    if( index == -1 ) // 3.3 sends storage 9999 for an empty slot
      continue;

    if( ( tab > Bag3 && tab != GearSet0 && !ItemMgr::isArmory( tab ) ) ||
        !isValidInventoryContainer( tab ) || index < 0 || index >= m_storageMap.at( tab )->getMaxSize() )
      return false;

    const InvSlotPair source{ tab, static_cast< int8_t >( index ) };
    desired[ slot ] = getItemAt( tab, index );
    if( !desired[ slot ] && tab == GearSet0 && index == slot )
      continue;
    if( !desired[ slot ] || !sources.insert( source ).second )
      return false;
    if( tab != GearSet0 )
      changes[ source ] = nullptr;
  }

  // Check armour against the destination job, including a new soul crystal,
  // before making any change to the actual character.
  auto& exd = Service< Data::ExdData >::ref();
  const auto& weapon = desired[ MainHand ];
  if( !weapon || !canEquip( *this, *weapon, MainHand, getClass() ) )
    return false;
  auto job = static_cast< ClassJob >( exd.getRow< Excel::Item >( weapon->getId() )->data().Class );
  if( auto crystal = desired[ SoulCrystal ] )
  {
    if( canEquip( *this, *crystal, SoulCrystal, job ) )
      job = static_cast< ClassJob >( exd.getRow< Excel::Item >( crystal->getId() )->data().Class );
    else if( storage[ SoulCrystal ] == GearSet0 && indices[ SoulCrystal ] == SoulCrystal )
      desired[ SoulCrystal ].reset();
    else
      return false;
  }
  for( uint16_t slot = OffHand; slot < SoulCrystal; ++slot )
  {
    if( !desired[ slot ] )
      continue;
    if( ( slot == OffHand && weapon->getSlot() == MainTwoHandedWeapon ) ||
        !canEquip( *this, *desired[ slot ], slot, job ) )
    {
      // A reference to the old slot cannot keep incompatible equipment
      // through a class change. A bad external source invalidates the set.
      if( storage[ slot ] != GearSet0 || indices[ slot ] != slot )
        return false;
      desired[ slot ].reset();
    }
  }

  // Reserve destinations in the projected inventory. An item being equipped
  // frees its slot, even if it is the last space in a full tab.
  auto store = [&]( uint16_t tab, const ItemPtr& item ) {
    if( !isValidInventoryContainer( tab ) )
      return false;
    for( int8_t i = 0; i < m_storageMap.at( tab )->getMaxSize(); ++i )
    {
      const InvSlotPair dest{ tab, i };
      const auto it = changes.find( dest );
      if( it == changes.end() ? getItemAt( tab, i ) : it->second )
        continue;
      changes[ dest ] = item;
      return true;
    }
    return false;
  };
  for( uint16_t slot = MainHand; slot <= SoulCrystal; ++slot )
  {
    auto old = getItemAt( GearSet0, slot );
    if( old == desired[ slot ] )
      continue;
    changes[ { GearSet0, static_cast< int8_t >( slot ) } ] = desired[ slot ];
    if( !old || std::find( desired.begin(), desired.end(), old ) != desired.end() )
      continue;
    const auto tab = ItemMgr::getCharaEquipSlotCategoryToArmoryId( old->getSlot() );
    // Prefer a direct swap with the piece coming out of this tab.
    if( tab && storage[ slot ] == tab )
    {
      auto source = changes.find( { tab, static_cast< int8_t >( indices[ slot ] ) } );
      if( source != changes.end() && !source->second )
      {
        source->second = old;
        continue;
      }
    }
    if( ( !tab || !store( tab, old ) ) && !store( Bag0, old ) && !store( Bag1, old ) &&
        !store( Bag2, old ) && !store( Bag3, old ) )
      return false;
  }

  GearSetChanges previous;
  std::set< InventoryType > modified;
  for( const auto& [ location, item ] : changes )
  {
    const auto [ tab, index ] = location;
    previous[ location ] = getItemAt( tab, index );
    m_storageMap.at( tab )->setItem( index, item );
    modified.insert( static_cast< InventoryType >( tab ) );
  }
  for( auto tab : modified )
    writeInventory( tab );

  // The client includes retained pieces in the operation batch, even when
  // reapplying the same set. They do not require a database write.
  for( int8_t slot = MainHand; slot <= SoulCrystal; ++slot )
    if( desired[ slot ] )
      previous.emplace( InvSlotPair{ GearSet0, slot }, desired[ slot ] );

  GearSetPackets packets( *this, std::move( previous ) );
  for( const auto& clear : packets.clears )
    server().queueForPlayer( getCharacterId(), clear );
  Network::Util::Packet::sendActorControlSelf( *this, getId(), GearSetEquipMsg, contextId );
  for( const auto& update : packets.updates )
    server().queueForPlayer( getCharacterId(), update );
  for( const auto& operation : packets.operations )
    server().queueForPlayer( getCharacterId(), operation );
  server().queueForPlayer( getCharacterId(), packets.batch );
  // The full GearSet0 snapshot closes the transaction and removes omitted
  // slots before the client processes class, appearance and stat changes.
  sendGearInventory();
  if( getClass() != job )
  {
    playerMgr().onClassJobChanged( *this, job );
  }
  else
  {
    refreshEquipment( true );
  }
  sendStatusEffectUpdate();
  return true;
}

void
Player::moveItem( uint16_t fromInventoryId, uint16_t fromSlotId, uint16_t toInventoryId, uint16_t toSlot )
{

  auto tmpItem = getItemAt( fromInventoryId, fromSlotId );
  if( !tmpItem || !isValidInventoryContainer( toInventoryId ) || toSlot >= m_storageMap[ toInventoryId ]->getMaxSize() ||
      !fitsArmouryTab( *tmpItem, toInventoryId ) || ( toInventoryId == GearSet0 && !canEquip( *this, *tmpItem, toSlot, getClass() ) ) )
    return;

  if( m_storageMap[ toInventoryId ]->getItem( toSlot ) )
    return;

  m_storageMap[ fromInventoryId ]->setItem( fromSlotId, nullptr );
  m_storageMap[ toInventoryId ]->setItem( toSlot, tmpItem );

  writeInventory( static_cast< InventoryType >( toInventoryId ) );

  if( fromInventoryId != toInventoryId )
    writeInventory( static_cast< InventoryType >( fromInventoryId ) );

  if( static_cast< InventoryType >( toInventoryId ) == GearSet0 )
    equipItem( static_cast< GearSetSlot >( toSlot ), *tmpItem, true );

  if( static_cast< InventoryType >( fromInventoryId ) == GearSet0 )
    unequipItem( static_cast< GearSetSlot >( fromSlotId ), *tmpItem, true );

  if( static_cast< InventoryType >( toInventoryId ) == GearSet0 ||
      static_cast< InventoryType >( fromInventoryId ) == GearSet0 )
    sendStatusEffectUpdate(); // send if any equip is changed
}

bool Player::updateContainer( uint16_t storageId, uint16_t slotId, ItemPtr pItem )
{
  auto containerType = Manager::ItemMgr::getContainerType( storageId );

  auto pOldItem = getItemAt( storageId, slotId );
  m_storageMap[ storageId ]->setItem( slotId, pItem );

  switch( containerType )
  {
    case Armory:
    case Bag:
    case CurrencyCrystal:
    {
      writeInventory( static_cast< InventoryType >( storageId ) );
      break;
    }

    case GearSet:
    {
      if( pItem )
      {
        if( pOldItem )
          unequipItem( static_cast< GearSetSlot >( slotId ), *pOldItem, false );
        equipItem( static_cast< GearSetSlot >( slotId ), *pItem, true );
      }
      else if( pOldItem )
        unequipItem( static_cast< GearSetSlot >( slotId ), *pOldItem, true );

      writeInventory( static_cast< InventoryType >( storageId ) );
      break;
    }
    default:
      break;
  }

  return true;
}

void Player::splitItem( uint16_t fromInventoryId, uint16_t fromSlotId, uint16_t toInventoryId, uint16_t toSlot, uint16_t itemCount )
{
  if( !itemCount || !isValidInventoryContainer( fromInventoryId ) || !isValidInventoryContainer( toInventoryId ) ||
      fromInventoryId == Currency || toInventoryId == Currency || toInventoryId == Crystal ||
      toInventoryId == GearSet0 || toInventoryId == GearSet1 || ItemMgr::isArmory( toInventoryId ) ||
      fromSlotId >= m_storageMap[ fromInventoryId ]->getMaxSize() || toSlot >= m_storageMap[ toInventoryId ]->getMaxSize() ||
      m_storageMap[ toInventoryId ]->getItem( toSlot ) )
    return;

  auto fromItem = getItemAt( fromInventoryId, fromSlotId );
  if( !fromItem || fromItem->getStackSize() < itemCount || Inventory::isCrystal( fromItem->getId() ) )
    return;
  if( fromItem->getStackSize() == itemCount )
  {
    moveItem( fromInventoryId, fromSlotId, toInventoryId, toSlot );
    return;
  }

  // addItem would also store the split stack in the first free bag slot.
  auto newItem = createItem( fromItem->getId(), itemCount, fromItem->isHq() );
  if( !newItem )
    return;

  fromItem->setStackSize( fromItem->getStackSize() - itemCount );

  updateContainer( fromInventoryId, fromSlotId, fromItem );
  updateContainer( toInventoryId, toSlot, newItem );

  writeItem( fromItem );
}

void Player::mergeItem( uint16_t fromInventoryId, uint16_t fromSlotId, uint16_t toInventoryId, uint16_t toSlot )
{
  auto fromItem = m_storageMap[ fromInventoryId ]->getItem( fromSlotId );
  auto toItem = m_storageMap[ toInventoryId ]->getItem( toSlot );

  if( !fromItem || !toItem )
    return;

  if( fromItem->getId() != toItem->getId() ||
    fromItem->isHq() != toItem->isHq() )
  return;

  uint32_t stackSize = fromItem->getStackSize() + toItem->getStackSize();
  uint32_t maxStack = fromItem->getMaxStackSize();
  uint32_t stackOverflow = stackSize > maxStack ? ( stackSize - maxStack ) : 0;

  // we can destroy the original stack if there's no overflow
  if( stackOverflow == 0 )
  {
    m_storageMap[ fromInventoryId ]->removeItem( fromSlotId );
    deleteItemDb( fromItem );
    updateContainer( fromInventoryId, fromSlotId, nullptr );
  }
  else
  {
    fromItem->setStackSize( stackOverflow );
    writeItem( fromItem );
    updateContainer( fromInventoryId, fromSlotId, fromItem );
  }

  toItem->setStackSize( std::min( stackSize, maxStack ) );
  writeItem( toItem );

  updateContainer( toInventoryId, toSlot, toItem );
}

Player::InvSlotPair Player::swapItem( uint16_t fromInventoryId, uint16_t fromSlotId, uint16_t toInventoryId, uint16_t toSlot )
{
  auto fromItem = getItemAt( fromInventoryId, fromSlotId );
  auto toItem = getItemAt( toInventoryId, toSlot );

  if( !fromItem || !toItem || !fitsArmouryTab( *fromItem, toInventoryId ) || !fitsArmouryTab( *toItem, fromInventoryId ) ||
      ( toInventoryId == GearSet0 && !canEquip( *this, *fromItem, toSlot, getClass() ) ) ||
      ( fromInventoryId == GearSet0 && !canEquip( *this, *toItem, fromSlotId, getClass() ) ) )
    return { 0, -1 };

  // If the armoury section is full, return the unequipped item to the vacated bag slot.
  if( ItemMgr::isEquipment( toInventoryId ) && fromInventoryId <= Bag3 )
  {
    const auto armory = ItemMgr::getCharaEquipSlotCategoryToArmoryId( toItem->getSlot() );
    if( armory )
    {
      const auto slot = getFreeContainerSlot( armory );
      if( slot.second >= 0 )
      {
        updateContainer( fromInventoryId, fromSlotId, nullptr );
        fromInventoryId = armory;
        fromSlotId = slot.second;
      }
    }
  }

  updateContainer( toInventoryId, toSlot, fromItem );
  updateContainer( fromInventoryId, fromSlotId, toItem );

  if( static_cast< InventoryType >( toInventoryId ) == GearSet0 ||
    static_cast< InventoryType >( fromInventoryId ) == GearSet0 )
    sendStatusEffectUpdate(); // send if any equip is changed
  return { fromInventoryId, static_cast< int8_t >( fromSlotId ) };
}

void Player::discardItem( uint16_t fromInventoryId, uint16_t fromSlotId )
{
  // i am not entirely sure how this should be generated or if it even is important for us...
  uint32_t sequence = getNextInventorySequence();

  auto fromItem = m_storageMap[ fromInventoryId ]->getItem( fromSlotId );
  if( !fromItem )
    return;

  deleteItemDb( fromItem );

  m_storageMap[ fromInventoryId ]->removeItem( fromSlotId, false );
  updateContainer( fromInventoryId, fromSlotId, nullptr );

  auto invTransPacket = makeZonePacket< FFXIVIpcItemOperation >( getId() );
  invTransPacket->data().contextId = sequence;
  invTransPacket->data().srcEntity = getId();
  invTransPacket->data().srcStorageId = fromInventoryId;
  invTransPacket->data().srcCatalogId = fromItem->getId();
  invTransPacket->data().srcStack = fromItem->getStackSize();
  invTransPacket->data().srcContainerIndex = fromSlotId;
  invTransPacket->data().operationType = Common::ITEM_OPERATION_TYPE::ITEM_OPERATION_TYPE_DELETEITEM;
  server().queueForPlayer( getCharacterId(), invTransPacket );

  auto invTransFinPacket = makeZonePacket< FFXIVIpcItemOperationBatch >( getId() );
  invTransFinPacket->data().contextId = sequence;
  invTransFinPacket->data().operationId = sequence;
  invTransFinPacket->data().operationType = Common::ITEM_OPERATION_TYPE::ITEM_OPERATION_TYPE_DELETEITEM;
  server().queueForPlayer( getCharacterId(), invTransFinPacket );
}

uint16_t Player::calculateItemLevel()
{
  uint32_t iLvlResult = 0;

  auto gearSetMap = m_storageMap[ GearSet0 ]->getItemMap();

  auto it = gearSetMap.begin();

  while( it != gearSetMap.end() )
  {
    auto currItem = it->second;

    if( currItem && currItem->getCategory() != Common::ItemUICategory::SoulCrystal )
    {
      iLvlResult += currItem->getItemLevel();

      // If item is weapon and isn't one-handed
      if( currItem->isWeapon() && !World::Manager::ItemMgr::isOneHandedWeapon( currItem->getCategory() ) )
      {
        iLvlResult += currItem->getItemLevel();
      }
    }

    it++;
  }

  uint16_t ilvl = static_cast< uint16_t >( std::min( static_cast< int32_t >( iLvlResult / 13 ), 9999 ) );

  m_itemLevel = ilvl;
  return ilvl;
}

void Player::calculateBonusStats()
{
  m_bonusStats.fill( 0 );

  auto gearSetMap = m_storageMap[ GearSet0 ]->getItemMap();

  auto it = gearSetMap.begin();

  while( it != gearSetMap.end() )
  {
    auto pItem = it->second;

    if( pItem && pItem->getDurability() && pItem->getCategory() != Common::ItemUICategory::SoulCrystal )
    {
      auto& exd = Common::Service< Data::ExdData >::ref();
      for( const auto& meld : pItem->materia )
      {
        if( !meld.type )
          continue;
        auto pMateria = exd.getRow< Excel::Materia >( meld.type );
        if( pMateria && meld.grade < std::size( pMateria->data().ParamValue ) &&
            pMateria->data().Param < m_bonusStats.size() )
          m_bonusStats[ pMateria->data().Param ] += pMateria->data().ParamValue[ meld.grade ];
      }

      auto baseParams = pItem->getBaseParams();
      for( auto i = 0; i < 6; ++i )
      {
        auto itemBaseParam = baseParams[ i ].baseParam;
        auto itemBaseVal = baseParams[ i ].value;
        if( itemBaseParam != static_cast< uint8_t >( Common::BaseParam::None ) && itemBaseParam < m_bonusStats.size() )
          m_bonusStats[ itemBaseParam ] += itemBaseVal;
      }

      m_bonusStats[ static_cast< uint8_t >( Common::BaseParam::Defense ) ] += pItem->getDefense();
      m_bonusStats[ static_cast< uint8_t >( Common::BaseParam::MagicDefense ) ] += pItem->getDefenseMag();
    }

    it++;
  }
}


ItemPtr Player::getEquippedWeapon()
{
  return getItemAt( GearSet0, GearSetSlot::MainHand );
}

uint16_t Player::getFreeSlotsInBags()
{
  uint16_t slots = 0;
  for( uint8_t container : { Bag0, Bag1, Bag2, Bag3 } )
  {
    const auto& storage = m_storageMap[ container ];
    slots += ( storage->getMaxSize() - storage->getEntryCount() );
  }
  return slots;
}

bool Player::collectHandInItems( std::vector< uint32_t > itemIds )
{
  // todo: figure out how the game gets the required stack count
  const auto& container = m_storageMap[ HandIn ];

  std::vector< uint8_t > foundItems;

  auto itemMap = container->getItemMap();

  for( auto& item : itemMap )
  {
    for( auto needle : itemIds )
    {
      if( item.second->getId() == needle )
      {
        foundItems.push_back( item.first );
        break;
      }
    }
  }

  // couldn't find all the items required
  if( foundItems.size() != itemIds.size() )
    return false;

  // Retire each traded item in the database and notify the client of the cleared slot.
  for( auto slot : foundItems )
    discardItem( HandIn, slot );

  return true;
}

uint32_t Player::getNextInventorySequence()
{
  return m_inventorySequence++;
}

ItemPtr Player::dropInventoryItem( Sapphire::Common::InventoryType storageId, uint8_t slotId )
{
  auto& container = m_storageMap[ storageId ];

  auto item = container->getItem( slotId );
  if( !item )
    return nullptr;

  // unlink item
  container->removeItem( slotId, false );
  updateContainer( storageId, slotId, nullptr );

  auto seq = getNextInventorySequence();

  // send inv update
  auto invTransPacket = makeZonePacket< FFXIVIpcItemOperation >( getId() );
  invTransPacket->data().contextId = seq;
  invTransPacket->data().dstEntity = getId();
  invTransPacket->data().dstStorageId = storageId;
  invTransPacket->data().dstCatalogId = item->getId();
  invTransPacket->data().dstStack = item->getStackSize();
  invTransPacket->data().dstContainerIndex = slotId;
  invTransPacket->data().operationType = Common::ITEM_OPERATION_TYPE::ITEM_OPERATION_TYPE_DELETEITEM;
  server().queueForPlayer( getCharacterId(), invTransPacket );

  auto invTransFinPacket = makeZonePacket< FFXIVIpcItemOperationBatch >( getId() );
  invTransFinPacket->data().contextId = seq;
  invTransFinPacket->data().operationId = seq;
  invTransFinPacket->data().operationType = Common::ITEM_OPERATION_TYPE::ITEM_OPERATION_TYPE_DELETEITEM;
  server().queueForPlayer( getCharacterId(), invTransFinPacket );

  return item;
}

void Player::addSoldItem( SoldItem sale )
{
  if( m_soldItems.size() >= 10 )
    m_soldItems.pop_back();
  m_soldItems.emplace_front( std::move( sale ) );
}

std::deque< Player::SoldItem >& Player::getSoldItems()
{
  return m_soldItems;
}

void Player::clearSoldItems()
{
  m_soldItems.clear();
}

bool Player::getFreeInventoryContainerSlot( Inventory::InventoryContainerPair& containerPair ) const
{
  for( auto bagId : { Bag0, Bag1, Bag2, Bag3 } )
  {
    auto needle = m_storageMap.find( bagId );
    if( needle == m_storageMap.end() )
      continue;

    auto& container = needle->second;

    for( uint16_t idx = 0; idx < container->getMaxSize(); idx++ )
    {
      auto item = container->getItem( idx );
      if( !item )
      {
        containerPair = std::make_pair( bagId, idx );
        return true;
      }
    }
  }

  return false;
}

void Player::insertInventoryItem( Common::InventoryType type, uint16_t slot, const ItemPtr item )
{
  updateContainer( type, slot, item );

  sendItemChange( *this, type, slot, *item );
}

bool Player::findFirstItemWithId( uint32_t catalogId, Inventory::InventoryContainerPair& location, std::initializer_list< InventoryType > bags )
{
  for( auto bagId : bags )
  {
    auto& container = m_storageMap[ bagId ];

    for( const auto& item : container->getItemMap() )
    {
      if( ( item.second && item.second->getId() != catalogId ) || !item.second )
        continue;

      location = std::make_pair( bagId, item.first );

      return true;
    }
  }

  return false;
}
