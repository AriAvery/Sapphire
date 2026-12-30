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
#include "PlayerChange.h"
#include "Manager/PlayerMgr.h"
#include "Manager/MgrUtil.h"

#include <Service.h>

namespace Excel
{
  struct TripleTriadCardResident
  {
    uint16_t OwnershipBit;
    uint16_t SaleMgp;
    uint8_t Ranks[4];
    uint8_t Rarity;
    uint8_t Type;
    uint8_t SortKey;
    uint8_t padding;
  };
}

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

void Player::rebuildEquipmentModels()
{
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

  rebuildEquipmentModels();

  calculateStats();
  calculateItemLevel();
  if( sendUpdate )
  {
    Network::Util::Packet::sendEquip( *this );
    Network::Util::Packet::sendActorControlSelf( *this, getId(), SetItemLevel, getItemLevel() );
    Network::Util::Packet::sendBaseParams( *this );
    Network::Util::Packet::sendHudParam( *this );
  }
}


void Player::unequipItem( Common::GearSetSlot equipSlotId, Item& item, bool sendUpdate )
{
  rebuildEquipmentModels();

  if ( equipSlotId == SoulCrystal )
    unequipSoulCrystal();

  calculateStats();
  calculateItemLevel();

  if( sendUpdate )
  {
    Network::Util::Packet::sendEquip( *this );
    Network::Util::Packet::sendActorControlSelf( *this, getId(), SetItemLevel, getItemLevel() );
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

bool Player::claimTripleTriadCard( Db::Transaction& tx, uint16_t cardId )
{
  const auto card = Service< Data::ExdData >::ref().getRow< Excel::TripleTriadCardResident >( cardId );
  if( !card || card->data().OwnershipBit >= m_tripleTriadCards.size() * 8 )
  {
    return false;
  }

  auto cards = m_tripleTriadCards;
  const auto bit = card->data().OwnershipBit;
  const auto mask = static_cast< uint8_t >( 1u << ( bit % 8 ) );
  if( cards[ bit / 8 ] & mask )
  {
    return false;
  }

  cards[ bit / 8 ] |= mask;
  if( tx.execute( Db::CHARA_UP_TRIPLE_TRIAD_CARDS, std::vector< uint8_t >( cards.begin(), cards.end() ), getCharacterId() ) != 1 )
  {
    return false;
  }

  afterCommit( [this, cards, cardId]
  {
    m_tripleTriadCards = cards;
    Network::Util::Packet::sendActorControlSelf( *this, getId(), SetTripleTriadCardFlag, cardId, 1 );
  } );
  return true;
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

    auto res = db.queryOne( Db::JUMBO_SEL, countDraw, countDraw, player.getCharacterId() );
    if( !res )
      return false;

    ticket.draw = res->get< uint32_t >( 1 );
    ticket.number = res->get< uint32_t >( 2 );
    ticket.winning = res->get< uint32_t >( 3 );
    ticket.previousDraw = res->get< uint32_t >( 4 );
    ticket.previousNumber = res->get< uint32_t >( 5 );
    ticket.previousWinning = res->get< uint32_t >( 6 );
    ticket.claimedDraw = res->get< uint32_t >( 7 );
    ticket.sold = res->get< uint32_t >( 8 );
    return ticket.valid();
  }

  bool save( Entity::Player& player, const Ticket& ticket, uint32_t newBalance )
  {
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

    // single synchronous prepared statement: ticket + MGP (container_9) update is atomic
    auto mgpItem = player.getItemAt( Common::InventoryType::Currency, 9 );
    if( !mgpItem )
      return false;

    try
    {
      db.transaction( [ & ]( Db::Transaction& tx )
      {
        tx.execute( Db::JUMBO_UP, ticket.draw, ticket.number, ticket.winning, ticket.previousDraw,
                    ticket.previousNumber, ticket.previousWinning, ticket.claimedDraw, newBalance,
                    player.getCharacterId() );
      } );
    }
    catch( const Mysql::Error& )
    {
      return false;
    }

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

    for( auto res : db.query( Db::JUMBO_HISTORY, elapsed ) )
    {
      Winner winner{ res.get< uint32_t >( 1 ), res.get< uint32_t >( 2 ), res.get< std::string >( 3 ) };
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
    // Resolve outstanding ticket weeks skipped while the offline world slept.
    try
    {
      db.transaction( [ & ]( Db::Transaction& tx )
      {
        tx.execute( Db::JUMBO_CREATE, draw, winning );
        tx.execute( Db::JUMBO_CATCHUP, draw );
        tx.execute( Db::JUMBO_ARCHIVE, draw );
      } );
    }
    catch( const Mysql::Error& )
    {
      return false;
    }

    // fetch the authoritative winning number (may be from a previous insert)
    auto res = db.queryOne( Db::JUMBO_RESULT, draw );
    if( !res )
      return false;

    out = res->get< uint32_t >( 1 );
    return out <= 9999;
  }
}

namespace Sapphire::World::Cactpot
{
  bool load( Entity::Player& player, Ticket& ticket )
  {
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

    auto res = db.queryOne( Db::CACTPOT_SEL, player.getCharacterId() );
    if( !res )
      return false;

    ticket.day = res->get< uint32_t >( 1 );
    ticket.used = res->get< uint32_t >( 2 );
    ticket.board = res->get< uint32_t >( 3 );
    ticket.mask = res->get< uint32_t >( 4 );
    return ticket.valid();
  }

  bool save( Entity::Player& player, const Ticket& ticket, uint32_t newBalance )
  {
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

    // single synchronous prepared statement: ticket + MGP (container_9) update is atomic
    auto mgpItem = player.getItemAt( Common::InventoryType::Currency, 9 );
    if( !mgpItem )
      return false;

    try
    {
      db.transaction( [ & ]( Db::Transaction& tx )
      {
        tx.execute( Db::CACTPOT_UP, ticket.day, ticket.used, ticket.board, ticket.mask, newBalance,
                    player.getCharacterId() );
      } );
    }
    catch( const Mysql::Error& )
    {
      return false;
    }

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
  const auto slot = static_cast< uint16_t >( type ) - 1;
  const auto catalog = currencyTypeToItem( type );
  if( !amount || !catalog || slot >= m_storageMap[ Currency ]->getMaxSize() )
    return;

  commitChange( [&]( Db::Transaction& )
  {
    auto item = getItemAt( Currency, slot );
    if( !item )
    {
      item = make_Item( 0, catalog );
      item->setStackSize( 0 );
      changeSlot( m_storageMap[ Currency ], slot, item );
    }
    const auto balance = item->getStackSize();
    const auto credit = std::min( amount, item->getMaxStackSize() - balance );
    if( !credit )
      return false;
    changeStack( item, balance + credit );
    writeCurrencyItem( type );
    sendItemChange( *this, Currency, slot, *item );
    return true;
  } );
}

void Player::removeCurrency( Common::CurrencyType type, uint32_t amount )
{

  const auto slot = static_cast< uint8_t >( type ) - 1;
  auto currItem = m_storageMap[ Currency ]->getItem( slot );

  if( !currItem )
    return;

  commitChange( [&]( Db::Transaction& )
  {
    const auto balance = currItem->getStackSize();
    changeStack( currItem, balance - std::min( balance, amount ) );
    writeCurrencyItem( type );
    sendItemChange( *this, Currency, slot, *currItem );
    return true;
  } );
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
  commitChange( [&]( Db::Transaction& )
  {
    changeStack( pItem, count - std::min( count, amount ) );
    writeItem( pItem );
    sendCrystalUpdate( *this, *pItem );
    return true;
  } );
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
  if( m_change )
    m_change->bags.insert( type );
  else
    flushInventory( type );
}

void Player::flushInventory( InventoryType type )
{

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

  writePlayer( m_change, query );
}

void Player::writeItem( ItemPtr pItem ) const
{
  const auto& materia = pItem->materia;
  writePlayer( m_change, Db::CHARA_ITEMGLOBAL_UP, pItem->getStackSize(), pItem->getDurability(),
              pItem->getStain(), pItem->getPattern(), pItem->getSpiritbond(),
              materia[ 0 ].packed(), materia[ 1 ].packed(), materia[ 2 ].packed(),
              materia[ 3 ].packed(), materia[ 4 ].packed(), pItem->getUId() );
}

void Player::writeCurrencyItem( CurrencyType type )
{
  const auto slot = static_cast< uint16_t >( type ) - 1;
  const auto balance = m_storageMap[ Currency ]->getItem( slot )->getStackSize();
  writePlayer( m_change, fmt::format( "UPDATE charaitemcurrency SET container_{} = {} "
                                      "WHERE CharacterId = {} AND storageId = {}", slot, balance,
                                      getCharacterId(), static_cast< uint16_t >( Currency ) ) );
}

void Player::deleteItemDb( ItemPtr item ) const
{
  writePlayer( m_change, Db::CHARA_ITEMGLOBAL_DELETE, item->getUId() );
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
  ItemPtr granted;
  commitChange( [&]( Db::Transaction& )
  {
    granted = grantItem( catalogId, quantity, isHq, silent, canMerge, soldEquipment );
    return granted != nullptr;
  } );
  return granted;
}

ItemPtr Player::grantItem( uint32_t catalogId, uint32_t quantity, bool isHq, bool silent, bool canMerge, const Item* soldEquipment )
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

      changeStack( pItem, pItem->getStackSize() + quantity );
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

        changeStack( item, newStackSize );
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
  changeSlot( storage, freeBagSlot.second, item );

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
  return commitChange( [&]( Db::Transaction& ) { return takeItem( catalogId, quantity, isHq ); } );
}

bool Player::takeItem( uint32_t catalogId, uint32_t quantity, bool isHq )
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
          changeStack( item, newStackSize );
          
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

  enum class EquipError : uint32_t
  {
    None,
    InvalidSource,
    StorageFull,
    WrongClass = 703,
    LevelTooLow = 707,
    ClassLocked = 714,
    TwoHanded = 798
  };

  enum : uint32_t
  {
    PreviousGearSet = 100,
    RecommendedGearSet = 254
  };

  EquipError checkEquip( Entity::Player& player, const Sapphire::Item& item, uint16_t slot, ClassJob destination )
  {
    static constexpr uint16_t armory[] = {
      ArmoryMain, ArmoryOff, ArmoryHead, ArmoryBody, ArmoryHand, ArmoryWaist, ArmoryLegs,
      ArmoryFeet, ArmoryEar, ArmoryNeck, ArmoryWrist, ArmoryRing, ArmoryRing, ArmorySoulCrystal
    };
    if( slot >= std::size( armory ) ||
        ( ItemMgr::getCharaEquipSlotCategoryToArmoryId( item.getSlot() ) != armory[ slot ] &&
          !( slot == OffHand && item.getSlot() == MainOrOffHand ) ) )
    {
      return EquipError::InvalidSource;
    }

    auto& exd = Common::Service< Data::ExdData >::ref();
    auto pItem = exd.getRow< Excel::Item >( item.getId() );
    if( !pItem )
    {
      return EquipError::InvalidSource;
    }
    const auto& data = pItem->data();
    const auto job = static_cast< uint8_t >( destination );
    if( slot == MainHand || slot == SoulCrystal )
    {
      auto pClass = exd.getRow< Excel::ClassJob >( data.Class );
      if( !pClass || !data.Class || pClass->data().WorkIndex < 0 || pClass->data().WorkIndex >= Common::ARRSIZE_CLASSJOB )
      {
        return EquipError::InvalidSource;
      }
      if( slot == SoulCrystal )
      {
        auto pCurrent = exd.getRow< Excel::ClassJob >( job );
        if( !pCurrent || pCurrent->data().MainClass != pClass->data().MainClass ||
            pClass->data().JobCrystalItemId != item.getId() )
        {
          return EquipError::InvalidSource;
        }
      }
      destination = static_cast< ClassJob >( data.Class );
    }
    else
    {
      auto category = exd.getRow< Excel::ClassJobCategory >( data.CondClassJob );
      if( !category || job >= std::size( category->data().ClassJob ) )
      {
        return EquipError::InvalidSource;
      }
      if( !category->data().ClassJob[ job ] )
      {
        return EquipError::WrongClass;
      }
    }

    const auto level = player.getLevelForClass( destination );
    if( !level && slot == MainHand && data.EquipLevel )
    {
      return EquipError::ClassLocked;
    }
    return level < data.EquipLevel ? EquipError::LevelTooLow : EquipError::None;
  }

  bool canEquip( Entity::Player& player, const Sapphire::Item& item, uint16_t slot, ClassJob destination )
  {
    return checkEquip( player, item, slot, destination ) == EquipError::None;
  }
}// namespace

bool Player::applyGearSet( uint32_t contextId, const uint16_t ( &storage )[ SoulCrystal + 1 ],
                           const int16_t ( &indices )[ SoulCrystal + 1 ] )
{
  return applyEquipment( contextId, storage, indices, true );
}

// A direct weapon change retains each compatible slot. Resolve the whole
// set before committing, including the soul crystal and displaced off-hand.
bool Player::changeMainHand( uint16_t tab, uint16_t index, bool preferArmory )
{
  if( ( tab != ArmoryMain && tab > Bag3 ) || index > INT8_MAX )
    return false;
  uint16_t storage[ SoulCrystal + 1 ]{ tab };
  int16_t indices[ SoulCrystal + 1 ]{ static_cast< int16_t >( index ) };
  for( uint16_t slot = OffHand; slot <= SoulCrystal; ++slot )
  {
    storage[ slot ] = GearSet0;
    indices[ slot ] = slot;
  }
  return applyEquipment( std::nullopt, storage, indices, preferArmory );
}

bool Player::applyEquipment( std::optional< uint32_t > contextId, const uint16_t ( &storage )[ SoulCrystal + 1 ],
                             const int16_t ( &indices )[ SoulCrystal + 1 ], bool preferArmory )
{
  const auto reject = [ this, contextId ]( EquipError reason = EquipError::InvalidSource )
  {
    if( !contextId )
    {
      return false;
    }
    if( reason == EquipError::InvalidSource )
    {
      Network::Util::Packet::sendChat( *this, ChatType::SystemMessage,
                                      "Unable to equip gear set. Check the items and available inventory space." );
    }
    else if( reason == EquipError::StorageFull )
    {
      Network::Util::Packet::sendActorControlSelf( *this, getId(), GearsetEquipStorageError, *contextId );
    }
    else
    {
      Network::Util::Packet::sendActorControlSelf( *this, getId(), GearsetEquipSlotError, *contextId, MainHand,
                                                  static_cast< uint32_t >( reason ) );
    }
    return false;
  };
  if( contextId && *contextId > PreviousGearSet && *contextId != RecommendedGearSet )
  {
    return reject();
  }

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
    {
      return reject();
    }

    const InvSlotPair source{ tab, static_cast< int8_t >( index ) };
    desired[ slot ] = getItemAt( tab, index );
    if( !desired[ slot ] && tab == GearSet0 && index == slot )
      continue;
    if( !desired[ slot ] || !sources.insert( source ).second )
    {
      return reject();
    }
    if( tab != GearSet0 )
      changes[ source ] = nullptr;
  }

  // Check armour against the destination job, including a new soul crystal,
  // before making any change to the actual character.
  auto& exd = Service< Data::ExdData >::ref();
  const auto& weapon = desired[ MainHand ];
  if( !weapon )
  {
    return reject();
  }
  const auto mainError = checkEquip( *this, *weapon, MainHand, getClass() );
  if( mainError != EquipError::None )
  {
    return reject( mainError );
  }
  auto job = static_cast< ClassJob >( exd.getRow< Excel::Item >( weapon->getId() )->data().Class );
  if( auto crystal = desired[ SoulCrystal ] )
  {
    if( canEquip( *this, *crystal, SoulCrystal, job ) )
      job = static_cast< ClassJob >( exd.getRow< Excel::Item >( crystal->getId() )->data().Class );
    else if( storage[ SoulCrystal ] == GearSet0 && indices[ SoulCrystal ] == SoulCrystal )
      desired[ SoulCrystal ].reset();
    else
    {
      return reject();
    }
  }
  std::array< EquipError, SoulCrystal + 1 > errors{};
  for( uint16_t slot = OffHand; slot < SoulCrystal; ++slot )
  {
    if( !desired[ slot ] )
    {
      continue;
    }
    auto error = checkEquip( *this, *desired[ slot ], slot, job );
    // A blocked off hand takes precedence over class and level restrictions.
    if( slot == OffHand && weapon->getSlot() == MainTwoHandedWeapon && error != EquipError::InvalidSource )
    {
      error = EquipError::TwoHanded;
    }
    if( error == EquipError::None )
    {
      continue;
    }

    // Saved and previous sets report skipped parts. Reserve their source
    // slots so displaced equipment cannot overwrite the rejected items.
    if( contextId && *contextId <= PreviousGearSet && error != EquipError::InvalidSource &&
        desired[ slot ]->getStackSize() == 1 && fitsArmouryTab( *desired[ slot ], storage[ slot ] ) )
    {
      errors[ slot ] = error;
      changes.erase( { storage[ slot ], static_cast< int8_t >( indices[ slot ] ) } );
    }
    else if( storage[ slot ] != GearSet0 || indices[ slot ] != slot )
    {
      return reject();
    }
    desired[ slot ].reset();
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
    // A manual bag swap uses the armoury if possible, otherwise the exact
    // bag slot freed by the incoming weapon (even when other bags are full).
    if( !contextId && slot == MainHand && storage[ slot ] <= Bag3 )
    {
      if( !preferArmory || !store( ArmoryMain, old ) )
        changes[ { storage[ slot ], static_cast< int8_t >( indices[ slot ] ) } ] = old;
      continue;
    }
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
    {
      return reject( EquipError::StorageFull );
    }
  }

  GearSetChanges previous;
  commitChange( [&]( Db::Transaction& )
  {
    for( const auto& [ location, item ] : changes )
    {
      const auto [ tab, index ] = location;
      previous[ location ] = getItemAt( tab, index );
      changeSlot( m_storageMap.at( tab ), index, item );
      writeInventory( static_cast< InventoryType >( tab ) );
    }
    return true;
  } );

  if( contextId )
  {
    // The client includes retained pieces in the operation batch, even when
    // reapplying the same set. They do not require a database write.
    for( int8_t slot = MainHand; slot <= SoulCrystal; ++slot )
      if( desired[ slot ] )
        previous.emplace( InvSlotPair{ GearSet0, slot }, desired[ slot ] );

    GearSetPackets packets( *this, std::move( previous ) );
    for( const auto& clear : packets.clears )
      server().queueForPlayer( getCharacterId(), clear );
    // The result consumes the failed-slot flags. Publish them only after the commit.
    for( uint16_t slot = OffHand; slot < SoulCrystal; ++slot )
    {
      if( errors[ slot ] != EquipError::None )
      {
        Network::Util::Packet::sendActorControlSelf( *this, getId(), GearsetEquipSlotError, *contextId, slot,
                                                    static_cast< uint32_t >( errors[ slot ] ) );
      }
    }
    Network::Util::Packet::sendActorControlSelf( *this, getId(), GearSetEquipMsg, *contextId );
    for( const auto& update : packets.updates )
      server().queueForPlayer( getCharacterId(), update );
    for( const auto& operation : packets.operations )
      server().queueForPlayer( getCharacterId(), operation );
    server().queueForPlayer( getCharacterId(), packets.batch );
  }
  else
  {
    // Manual moves already have an acknowledgement. Clear displaced
    // gear explicitly and publish its destination before the snapshot.
    for( const auto& [ location, item ] : changes )
      if( location.first != GearSet0 || !item )
        server().queueForPlayer( getCharacterId(), makeSlotUpdate( *this, location.first, location.second,
                                                                   getNextInventorySequence() ) );
  }
  // The full GearSet0 snapshot closes the transaction and removes omitted
  // slots before the client processes class, appearance and stat changes.
  sendGearInventory();
  rebuildEquipmentModels();
  if( getClass() != job )
    playerMgr().onClassJobChanged( *this, job );
  calculateStats();
  calculateItemLevel();
  Network::Util::Packet::sendEquip( *this );
  Network::Util::Packet::sendActorControlSelf( *this, getId(), SetItemLevel, getItemLevel() );
  Network::Util::Packet::sendBaseParams( *this );
  Network::Util::Packet::sendHudParam( *this );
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

  if( fromInventoryId != GearSet0 && toInventoryId == GearSet0 && toSlot == MainHand )
  {
    changeMainHand( fromInventoryId, fromSlotId, true );
    return;
  }

  commitChange( [&]( Db::Transaction& )
  {
    changeSlot( m_storageMap[ fromInventoryId ], fromSlotId, nullptr );
    changeSlot( m_storageMap[ toInventoryId ], toSlot, tmpItem );
    writeInventory( static_cast< InventoryType >( toInventoryId ) );
    writeInventory( static_cast< InventoryType >( fromInventoryId ) );
    return true;
  } );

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
  changeSlot( m_storageMap[ storageId ], slotId, pItem );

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
      writeInventory( static_cast< InventoryType >( storageId ) );
      afterCommit( [this, pItem, pOldItem, slotId]
      {
        const auto slot = static_cast< GearSetSlot >( slotId );
        if( pOldItem )
          unequipItem( slot, *pOldItem, !pItem );
        if( pItem )
          equipItem( slot, *pItem, true );
      } );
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
  if( !fromItem || fromItem->getStackSize() <= itemCount || Inventory::isCrystal( fromItem->getId() ) )
    return;

  commitChange( [&]( Db::Transaction& )
  {
    auto newItem = createItem( fromItem->getId(), itemCount, fromItem->isHq() );
    if( !newItem )
      return false;
    changeStack( fromItem, fromItem->getStackSize() - itemCount );
    writeItem( fromItem );
    updateContainer( toInventoryId, toSlot, newItem );
    return true;
  } );
}

void Player::mergeItem( uint16_t fromInventoryId, uint16_t fromSlotId, uint16_t toInventoryId, uint16_t toSlot )
{
  auto fromItem = getItemAt( fromInventoryId, fromSlotId );
  auto toItem = getItemAt( toInventoryId, toSlot );
  if( !fromItem || !toItem || fromItem == toItem || fromItem->getId() != toItem->getId() ||
      fromItem->isHq() != toItem->isHq() )
    return;

  const auto transfer = std::min( fromItem->getStackSize(), toItem->getMaxStackSize() - toItem->getStackSize() );
  if( !transfer )
    return;
  commitChange( [&]( Db::Transaction& )
  {
    if( transfer == fromItem->getStackSize() )
    {
      deleteItemDb( fromItem );
      updateContainer( fromInventoryId, fromSlotId, nullptr );
    }
    else
    {
      changeStack( fromItem, fromItem->getStackSize() - transfer );
      writeItem( fromItem );
    }
    changeStack( toItem, toItem->getStackSize() + transfer );
    writeItem( toItem );
    return true;
  } );
}

Player::InvSlotPair Player::swapItem( uint16_t fromInventoryId, uint16_t fromSlotId, uint16_t toInventoryId, uint16_t toSlot )
{
  auto fromItem = getItemAt( fromInventoryId, fromSlotId );
  auto toItem = getItemAt( toInventoryId, toSlot );

  if( !fromItem || !toItem || !fitsArmouryTab( *fromItem, toInventoryId ) || !fitsArmouryTab( *toItem, fromInventoryId ) ||
      ( toInventoryId == GearSet0 && !canEquip( *this, *fromItem, toSlot, getClass() ) ) ||
      ( fromInventoryId == GearSet0 && !canEquip( *this, *toItem, fromSlotId, getClass() ) ) )
    return { 0, -1 };

  if( fromInventoryId != GearSet0 && toInventoryId == GearSet0 && toSlot == MainHand )
  {
    InvSlotPair destination{ fromInventoryId, static_cast< int8_t >( fromSlotId ) };
    if( fromInventoryId <= Bag3 )
    {
      const auto armory = getFreeContainerSlot( ArmoryMain );
      if( armory.second >= 0 )
        destination = armory;
    }
    return changeMainHand( fromInventoryId, fromSlotId, true ) ? destination : InvSlotPair{ 0, -1 };
  }
  if( toInventoryId != GearSet0 && fromInventoryId == GearSet0 && fromSlotId == MainHand )
    return changeMainHand( toInventoryId, toSlot, false ) ? InvSlotPair{ GearSet0, MainHand } : InvSlotPair{ 0, -1 };

  commitChange( [&]( Db::Transaction& )
  {
    // When the armoury is full, reuse the bag slot vacated by the equipped item.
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
    return true;
  } );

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

  commitChange( [&]( Db::Transaction& )
  {
    deleteItemDb( fromItem );
    return updateContainer( fromInventoryId, fromSlotId, nullptr );
  } );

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

  // Unlink only. Estate transfers keep the same global item.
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
