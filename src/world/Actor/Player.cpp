#include <Common.h>
#include "FreeCompany/FcBonuses.h"
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include <Logging/Logger.h>
#include <Exd/ExdData.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numeric>
#include <utility>
#include <Service.h>

#include "Session.h"
#include "Player.h"
#include "PlayerChange.h"
#include "BNpc.h"

#include "Manager/TerritoryMgr.h"
#include <Random/RNGMgr.h>
#include "Manager/PlayerMgr.h"
#include "Manager/PartyMgr.h"
#include "Manager/WarpMgr.h"
#include "Manager/FreeCompanyMgr.h"
#include "Manager/MapMgr.h"
#include "Manager/MgrUtil.h"
#include "Manager/ActionMgr.h"
#include "Action/ItemAction.h"
#include "Action/Job/Arcanist.h"
#include "xiv_offline/OfflineParty.h"

#include "Territory/InstanceContent.h"
#include "Territory/InstanceObjectCache.h"

#include "Network/GameConnection.h"
#include "Network/PacketContainer.h"
#include "Network/CommonActorControl.h"
#include "Network/PacketWrappers/ActorControlPacket.h"
#include "Network/PacketWrappers/ActorControlSelfPacket.h"

#include "Network/PacketWrappers/PlayerSpawnPacket.h"
#include "Network/PacketWrappers/EffectPacket1.h"
#include "Network/PacketWrappers/InitZonePacket.h"
#include "Network/PacketWrappers/WarpPacket.h"

#include "Network/Util/PacketUtil.h"

#include "Action/Action.h"

#include "Math/CalcStats.h"

#include "WorldServer.h"

#include <Manager/TaskMgr.h>
#include <Task/ActionIntegrityTask.h>

using namespace Sapphire;
using namespace Sapphire::Common;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::Network::ActorControl;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Entity;

using InventoryMap = std::map< uint16_t, Sapphire::ItemContainerPtr >;
using InvSlotPair = std::pair< uint16_t, int8_t >;
using InvSlotPairVec = std::vector< InvSlotPair >;

namespace
{
  bool isValidPose( uint32_t stance, uint32_t pose )
  {
    // Highest index for standing, weapon drawn, chair, ground and bed. Zero is the default.
    constexpr Player::PosePreferences maxPose{ 4, 1, 2, 3, 2 };
    return stance < maxPose.size() && pose <= maxPose[ stance ];
  }

  bool isNonBlockingRange( const Event::EventHandler& event )
  {
    if( event.getEventType() != Event::EventHandler::WithinRange || event.getType() != Event::EventHandler::Quest )
      return false;
    // A trigger can finish without ever playing a scene.
    if( !event.hasPlayedScene() )
      return true;
    using Key = std::pair< uint32_t, uint16_t >;
    static constexpr Key scenes[] = {
#include "Event/RangeMessageScenes.inc"
    };
    return event.acceptsReturn( event.getSceneId() ) && !event.isCutscene() &&
           std::binary_search( std::begin( scenes ), std::end( scenes ), Key{ event.getId(), event.getSceneId() } );
  }

  bool testCondition( const Player::Condition& conditions, PlayerCondition flag )
  {
    const auto index = static_cast< uint8_t >( flag );
    return ( conditions[ index / 8 ] & ( 1u << ( index % 8 ) ) ) != 0;
  }

  void writeCondition( Player::Condition& conditions, PlayerCondition flag, bool enabled )
  {
    if( !isServerCondition( flag ) )
      return;

    const auto setBit = [ &conditions ]( PlayerCondition condition, bool value ) {
      const auto index = static_cast< uint8_t >( condition );
      auto& byte = conditions[ index / 8 ];
      const auto mask = static_cast< uint8_t >( 1u << ( index % 8 ) );
      if( value )
        byte |= mask;
      else
        byte &= ~mask;
    };

    // SetBattle writes both conditions. A later full snapshot must agree.
    setBit( flag, enabled );
    if( flag == PlayerCondition::InCombat )
      setBit( PlayerCondition::OutOfCombat, !enabled );
    else if( flag == PlayerCondition::OutOfCombat )
      setBit( PlayerCondition::InCombat, !enabled );
  }
}// namespace

// player constructor
Player::Player() :
  Chara( ObjKind::Player ),
  m_lastDBWrite( 0 ),
  m_bIsLogin( false ),
  m_characterId( 0 ),
  m_modelMainWeapon( 0 ),
  m_modelSubWeapon( 0 ),
  m_homePoint( 0 ),
  m_startTown( 0 ),
  m_townWarpFstFlags( 0 ),
  m_playTime( 0 ),
  m_lastActionTick( 0 ),
  m_bLoadingComplete( false ),
  m_bAutoattack( false ),
  m_markedForRemoval( false ),
  m_mount( 0 ),
  m_emoteMode( 0 ),
  m_directorInitialized( false ),
  m_onEnterEventDone( false ),
  m_falling( false ),
  m_pQueuedAction( nullptr ),
  m_partyId( 0 ),
  m_onlineStatusCustom( 0 ),
  m_onlineStatus( 0 ),
  m_bIsConnected( false )
{
  m_id = 0;
  m_configFlags = StoreNewItemsInArmouryChest;
  m_currentStance = Stance::Passive;
  m_onlineStatus = 0;
  m_status = ActorStatus::Idle;
  m_invincibilityType = InvincibilityType::InvincibilityNone;
  m_radius = 0.f;

  memset( m_name, 0, sizeof( m_name ) );
  memset( m_searchMessage, 0, sizeof( m_searchMessage ) );
  writeCondition( m_condition, PlayerCondition::OutOfCombat, true );
  std::fill( std::begin( m_classArray ), std::end( m_classArray ), 0 );
  std::fill( std::begin( m_expArray ), std::end( m_expArray ), 0 );

  for( auto& i : m_charaLandData )
  {
    memset( &i, 0xFF, 8 );
    memset( &i.landFlags, 0, 8 );
  }

  m_objSpawnIndexAllocator.init( MAX_DISPLAYED_EOBJS );
  m_actorSpawnIndexAllocator.init( MAX_DISPLAYED_ACTORS, true );
  initSpawnIdQueue();
}

Player::~Player() = default;

void Player::unload()
{
  // Cached players must not carry a shop or dialogue into the next session.
  m_eventHandlerMap.clear();
  // do one last update to db
  updateSql();
  // Cached players survive logout. Stop the meal clock after saving it.
  if( auto meal = getStatusEffectById( World::Action::ItemAction::WellFed ) )
    removeStatusEffect( meal->getSlot(), StatusRemoval::Silent );
  // reset isLogin and loading sequences just in case
  setIsLogin( false );
  setConnected( false );
  setLoadingComplete( false );
  // unset player for removal
  setMarkedForRemoval( false );
}

// TODO: add a proper calculation based on race / job / level / gear
uint32_t Player::getMaxHp()
{
  return m_maxHp;
}

uint32_t Player::getMaxMp()
{
  return m_maxMp;
}

uint32_t Player::getPrevTerritoryId() const
{
  return m_prevTerritoryId;
}

uint8_t Player::getGmRank() const
{
  return m_gmRank;
}

void Player::setGmRank( uint8_t rank )
{
  m_gmRank = rank;
}

bool Player::getGmInvis() const
{
  return m_gmInvis;
}

void Player::setGmInvis( bool invis )
{
  m_gmInvis = invis;
}

bool Player::isActingAsGm() const
{
  auto status = getOnlineStatus();
  return getGmRank() && ( status == OnlineStatus::GameMaster || status == OnlineStatus::GameMaster1 ||
                          status == OnlineStatus::GameMaster2 );
}

uint8_t Player::getMode() const
{
  return m_mode;
}

void Player::setMode( uint8_t mode )
{
  m_mode = mode;
}

uint8_t Player::getStartTown() const
{
  return m_startTown;
}

void Player::setMarkedForRemoval( bool removal )
{
  m_markedForRemoval = removal;
}

bool Player::isMarkedForRemoval() const
{
  return m_markedForRemoval;
}

Common::OnlineStatus Player::getOnlineStatus() const
{
  auto& exdData = Common::Service< Data::ExdData >::ref();

  uint32_t statusDisplayOrder = 0xFF14;
  auto applicableStatus = isConnected() ? static_cast< uint32_t >( OnlineStatus::Online ) : static_cast< uint32_t >( OnlineStatus::Offline );


  for( uint32_t i = 0; i < std::numeric_limits< decltype( m_onlineStatus ) >::digits; ++i )
  {
    bool bit = ( getFullOnlineStatusMask() >> i ) & 1;

    if( !bit )
      continue;

    auto pOnlineStatus = exdData.getRow< Excel::OnlineStatus >( i );
    if( !pOnlineStatus )
      continue;

    if( pOnlineStatus->data().ListOrder < statusDisplayOrder )
    {
      // todo: also check that the status can actually be set here, otherwise we need to ignore it (and ban the player obv)
      statusDisplayOrder = pOnlineStatus->data().ListOrder;
      applicableStatus = i;
    }
  }

  return static_cast< OnlineStatus >( applicableStatus );
}

void Player::setOnlineStatusMask( uint64_t status )
{
  m_onlineStatus = status;
}

uint64_t Player::getOnlineStatusMask() const
{
  return m_onlineStatus;
}

uint64_t Player::getFullOnlineStatusMask() const
{
  return m_onlineStatus | m_onlineStatusCustom;
}

/*! sets the list of current online status */
void Player::setOnlineStatusCustomMask( uint64_t status )
{
  m_onlineStatusCustom = status;
}

uint64_t Player::getOnlineStatusCustomMask() const
{
  return m_onlineStatusCustom;
}

void Player::addOnlineStatus( OnlineStatus status )
{
  uint64_t statusValue = 1ull << static_cast< uint8_t >( status );
  uint64_t newFlags = ( getOnlineStatusMask() | getOnlineStatusCustomMask() ) | statusValue;

  setOnlineStatusMask( newFlags );

  Network::Util::Packet::sendOnlineStatus( *this );
}

void Player::addOnlineStatus( const std::vector< Common::OnlineStatus >& status )
{
  uint64_t newFlags = getOnlineStatusMask();
  for( const auto& state : status )
  {
    uint64_t statusValue = 1ull << static_cast< uint8_t >( state );
    newFlags |= statusValue;
  }

  setOnlineStatusMask( newFlags );

  Network::Util::Packet::sendOnlineStatus( *this );
}

void Player::removeOnlineStatus( OnlineStatus status )
{
  uint64_t statusValue = 1ull << static_cast< uint8_t >( status );
  uint64_t newFlags = getOnlineStatusMask();
  uint64_t newFlagsCustom = getOnlineStatusCustomMask();
  newFlags &= ~statusValue;
  newFlagsCustom &= ~statusValue;

  setOnlineStatusMask( newFlags );
  setOnlineStatusCustomMask( newFlagsCustom );

  Network::Util::Packet::sendOnlineStatus( *this );
}

void Player::removeOnlineStatus( const std::vector< Common::OnlineStatus >& status )
{
  uint64_t newFlags = getOnlineStatusMask();
  uint64_t newFlagsCustom = getOnlineStatusCustomMask();
  for( const auto& state : status )
  {
    uint64_t statusValue = 1ull << static_cast< uint8_t >( state );
    newFlags &= ~statusValue;
    newFlagsCustom &= ~statusValue;
  }

  setOnlineStatusMask( newFlags );
  setOnlineStatusCustomMask( newFlagsCustom );

  Network::Util::Packet::sendOnlineStatus( *this );
}

std::array< uint32_t, 5 > Player::getFcStatBonusSnapshot() const
{
  using namespace World::FcBonuses;
  return { value( *this, Attributes ), value( *this, Gathering ), value( *this, Perception ),
           value( *this, Craftsmanship ), value( *this, Control ) };
}

void Player::updateFcBonuses( uint64_t now )
{
  if( m_fcBonusCheckedAt == now )
    return;
  m_fcBonusCheckedAt = now;
  if( getFcStatBonusSnapshot() == m_fcStatBonuses )
    return;
  calculateStats();
  Network::Util::Packet::sendBaseParams( *this );
  Network::Util::Packet::sendHudParam( *this );
}

void Player::calculateStats()
{
  calculateBonusStats();

  uint8_t tribe = getLookAt( Common::CharaLook::Tribe );
  uint8_t level = getEffectiveLevel();
  auto job = static_cast< uint8_t >( getClass() );
  auto deity = getGuardianDeity();

  auto& exdData = Common::Service< Data::ExdData >::ref();

  auto classInfo = exdData.getRow< Excel::ClassJob >( job );
  auto tribeInfo = exdData.getRow< Excel::Tribe >( tribe );
  auto deityInfo = exdData.getRow< Excel::GuardianDeity >( deity );
  auto paramGrowthInfo = exdData.getRow< Excel::ParamGrow >( level );

  float base = Math::CalcStats::calculateBaseStat( *this );

  auto str = static_cast< uint32_t >( base * ( static_cast< float >( classInfo->data().STR ) / 100 ) ) + tribeInfo->data().STR;
  auto dex = static_cast< uint32_t >( base * ( static_cast< float >( classInfo->data().DEX ) / 100 ) ) + tribeInfo->data().DEX;
  auto vit = static_cast< uint32_t >( base * ( static_cast< float >( classInfo->data().VIT ) / 100 ) ) + tribeInfo->data().VIT;
  auto inte = static_cast< uint32_t >( base * ( static_cast< float >( classInfo->data().INT_ ) / 100 ) ) + tribeInfo->data().INT_;
  auto mnd = static_cast< uint32_t >( base * ( static_cast< float >( classInfo->data().MND ) / 100 ) ) + tribeInfo->data().MND;
  auto pie = static_cast< uint32_t >( base * ( static_cast< float >( classInfo->data().PIE ) / 100 ) ) + tribeInfo->data().PIE;

  // Class and job share a work index. Level sync limits the effective
  // allocation without changing the saved values.
  const auto& bonus = getPhysicalBonus();
  uint32_t remaining = paramGrowthInfo->data().PhysicalBonus;
  auto applied = [ & ]( size_t index ) {
    auto amount = std::min< uint32_t >( remaining, bonus[ index ] );
    remaining -= amount;
    return amount;
  };
  str += applied( 0 );
  dex += applied( 1 );
  vit += applied( 2 );
  inte += applied( 3 );
  mnd += applied( 4 );
  pie += applied( 5 );
  // Each learned attribute trait adds its own points, independent of the
  // player's saved allocation and shared class/job work index.
  const auto attributeBonus = [ level ]( int first, int second, int third ) {
    return ( level >= first ? 2 : 0 ) + ( level >= second ? 4 : 0 ) + ( level >= third ? 6 : 0 );
  };
  switch( getClass() )
  {
    case ClassJob::Gladiator: case ClassJob::Paladin:
    case ClassJob::Marauder: case ClassJob::Warrior:
    case ClassJob::Darkknight:
      vit += attributeBonus( 8, 16, 24 );
      break;
    case ClassJob::Lancer: case ClassJob::Dragoon:
    case ClassJob::Pugilist: case ClassJob::Monk:
      str += attributeBonus( 8, 16, 24 );
      break;
    case ClassJob::Conjurer: case ClassJob::Whitemage: case ClassJob::Astrologian:
      mnd += attributeBonus( 8, 14, 24 );
      break;
    case ClassJob::Arcanist: case ClassJob::Summoner: case ClassJob::Scholar:
      inte += attributeBonus( 14, 16, 32 );
      break;
    case ClassJob::Rogue: case ClassJob::Ninja: case ClassJob::Machinist:
      dex += attributeBonus( 8, 16, 24 );
      break;
    case ClassJob::Archer: case ClassJob::Bard:
      dex += attributeBonus( 14, 16, 32 );
      break;
    case ClassJob::Thaumaturge: case ClassJob::Blackmage:
      inte += attributeBonus( 8, 14, 32 );
      break;
    default: break;
  }
  setStatValue( BaseParam::Strength, str );
  setStatValue( BaseParam::Dexterity, dex );
  setStatValue( BaseParam::Vitality, vit );
  setStatValue( BaseParam::Intelligence, inte );
  setStatValue( BaseParam::Mind, mnd );
  setStatValue( BaseParam::Piety, pie );

  m_fcStatBonuses = getFcStatBonusSnapshot();
  if( const auto percent = m_fcStatBonuses[ 0 ] )
  {
    for( auto param : { BaseParam::Strength, BaseParam::Dexterity, BaseParam::Vitality,
                        BaseParam::Intelligence, BaseParam::Mind, BaseParam::Piety } )
    {
      const auto index = static_cast< uint32_t >( param );
      m_bonusStats[ index ] += ( m_baseStats[ index ] + m_bonusStats[ index ] ) * percent / 100;
    }
  }
  m_bonusStats[ static_cast< uint32_t >( BaseParam::Gathering ) ] += m_fcStatBonuses[ 1 ];
  m_bonusStats[ static_cast< uint32_t >( BaseParam::Perception ) ] += m_fcStatBonuses[ 2 ];
  m_bonusStats[ static_cast< uint32_t >( BaseParam::Craftsmanship ) ] += m_fcStatBonuses[ 3 ];
  m_bonusStats[ static_cast< uint32_t >( BaseParam::Control ) ] += m_fcStatBonuses[ 4 ];

  auto determination = static_cast< uint32_t >( base );
  auto skillSpeed = paramGrowthInfo->data().ParamBase;
  auto spellSpeed = paramGrowthInfo->data().ParamBase;
  auto accuracy = paramGrowthInfo->data().ParamBase;
  auto critHitRate = paramGrowthInfo->data().ParamBase;
  auto parry = paramGrowthInfo->data().ParamBase;

  setStatValue( BaseParam::Determination, determination );
  setStatValue( BaseParam::SkillSpeed, skillSpeed );
  setStatValue( BaseParam::SpellSpeed, spellSpeed );
  setStatValue( BaseParam::CriticalHit, critHitRate );
  setStatValue( BaseParam::Accuracy, accuracy );
  setStatValue( BaseParam::Parry, parry );

  setStatValue( BaseParam::Haste, 100 );
  setStatValue( BaseParam::Defense, 0 );
  setStatValue( BaseParam::MagicDefense, 0 );

  setStatValue( BaseParam::FireResistance, classInfo->data().Element[0] );
  setStatValue( BaseParam::IceResistance, classInfo->data().Element[1] );
  setStatValue( BaseParam::WindResistance, classInfo->data().Element[2] );
  setStatValue( BaseParam::EarthResistance, classInfo->data().Element[3] );
  setStatValue( BaseParam::LightningResistance, classInfo->data().Element[4] );
  setStatValue( BaseParam::WaterResistance, classInfo->data().Element[5] );

  auto pOffHand = getItemAt( Common::GearSet0, Common::GearSetSlot::OffHand );
  auto pShield = pOffHand ? exdData.getRow< Excel::Item >( pOffHand->getId() ) : nullptr;
  setStatValue( BaseParam::BlockRate, pShield ? pShield->data().ShieldBlockRate : 0 );
  setStatValue( BaseParam::BlockStrength, pShield ? pShield->data().ShieldRate : 0 );

  World::Action::ItemAction::applyBonuses( *this );

  auto mainHand = getItemAt( Common::GearSet0, Common::GearSetSlot::MainHand );
  if( !mainHand )
  {
    setStatValue( BaseParam::AttackPower, str );
    return;
  }

  auto weaponType = mainHand->getCategory();
  if( weaponType == ItemUICategory::RoguesArm || weaponType == ItemUICategory::ArchersArm || weaponType == ItemUICategory::MachinistsArm )
  {
    setStatValue( BaseParam::AttackPower, dex );
    m_bonusStats[ static_cast< uint32_t >( BaseParam::AttackPower ) ] = m_bonusStats[ static_cast< uint32_t >( BaseParam::Dexterity ) ];
  }
  else
  {
    setStatValue( BaseParam::AttackPower, str );
    m_bonusStats[ static_cast< uint32_t >( BaseParam::AttackPower ) ] = m_bonusStats[ static_cast< uint32_t >( BaseParam::Strength ) ];
  }
  setStatValue( BaseParam::AttackMagicPotency, inte );
  setStatValue( BaseParam::HealingMagicPotency, mnd );
  m_bonusStats[ static_cast< uint32_t >( BaseParam::AttackMagicPotency ) ] = m_bonusStats[ static_cast< uint32_t >( BaseParam::Intelligence ) ];
  m_bonusStats[ static_cast< uint32_t >( BaseParam::HealingMagicPotency ) ] = m_bonusStats[ static_cast< uint32_t >( BaseParam::Mind ) ];

  setStatValue( BaseParam::PiercingResistance, 0 );

  m_maxMp = Math::CalcStats::calculateMaxMp( *this );

  m_maxHp = Math::CalcStats::calculateMaxHp( *this );

  if( m_mp > m_maxMp )
    m_mp = m_maxMp;

  if( m_hp > m_maxHp )
    m_hp = m_maxHp;
}

float Player::getPhysicalWeaponDamage()
{
  return getEquippedWeapon()->getPhysicalDmg();
}

float Player::getMagicalWeaponDamage()
{
  return getEquippedWeapon()->getMagicalDmg();
}

void Player::setAutoattack( bool mode )
{
  m_bAutoattack = mode;
}

bool Player::isAutoattackOn() const
{
  return m_bAutoattack;
}

uint32_t Player::getPlayTime() const
{
  return m_playTime;
}

uint8_t Player::getRace() const
{
  return getLookAt( CharaLook::Race );
}

uint8_t Player::getGender() const
{
  return getLookAt( CharaLook::Gender );
}

void Player::initSpawnIdQueue()
{
  m_actorSpawnIndexAllocator.freeAllSpawnIndexes();
}

bool Player::canSpawnGroup( size_t count ) const
{
  return m_actorSpawnIndexAllocator.hasCapacity( count );
}

// The ordinal is part of the viewer's allocation key only. It never becomes an entity ID.
static uint64_t spawnKey( uint32_t parentId, uint8_t ordinal )
{
  return ( static_cast< uint64_t >( ordinal ) << 32 ) | parentId;
}

bool Player::hasSpawnedActor( uint32_t actorId ) const
{
  return m_actorSpawnIndexAllocator.hasAllocation( spawnKey( actorId, 0 ) );
}

uint8_t Player::getSpawnIdForActorId( uint32_t actorId, uint8_t ordinal )
{
  auto index = m_actorSpawnIndexAllocator.getNextFreeSpawnIndex( spawnKey( actorId, ordinal ) );

  if( index == m_actorSpawnIndexAllocator.getAllocFailId() )
  {
    Logger::warn( "Failed to spawn Chara#{0} for Player#{1} - no remaining spawn indexes available. "
                  "Consider lowering InRangeDistance in world config.",
                  actorId, getId() );

    PlayerMgr::sendUrgent( *this,  "Failed to spawn Chara#{0} for you - no remaining spawn slots. See world log.", actorId );
  }

  return index;
}

bool Player::isActorSpawnIdValid( uint8_t spawnIndex )
{
  return m_actorSpawnIndexAllocator.isSpawnIndexValid( spawnIndex );
}

void Player::registerAetheryte( uint8_t aetheryteId )
{
  uint16_t index;
  uint8_t value;
  Util::valueToFlagByteIndexValue( aetheryteId, value, index );

  m_aetheryte[ index ] |= value;
  Network::Util::Packet::sendActorControlSelf( *this, getId(), LearnTeleport, aetheryteId, 1 );
}

bool Player::registerChocoboTaxiStand( uint16_t standId )
{
  if( standId >= m_chocoboTaxiStands.size() * 8 )
    return false;

  auto& flags = m_chocoboTaxiStands[ standId / 8 ];
  const auto mask = static_cast< uint8_t >( 1u << ( standId % 8 ) );
  if( flags & mask )
    return false;

  flags |= mask;
  Network::Util::Packet::sendActorControlSelf( *this, getId(), LearnChocoboTaxiStand, standId, 1 );
  return true;
}

const Player::ChocoboTaxiStandList& Player::getChocoboTaxiStands() const
{
  return m_chocoboTaxiStands;
}

bool Player::isAetheryteRegistered( uint8_t aetheryteId ) const
{
  uint16_t index;
  uint8_t value;
  Util::valueToFlagByteIndexValue( aetheryteId, value, index );

  return ( m_aetheryte[ index ] & value ) != 0;
}

Player::Discovery& Player::getDiscoveryBitmask()
{
  return m_discovery;
}

bool Player::isNewAdventurer() const
{
  return m_bNewAdventurer;
}

void Player::setNewAdventurer( bool state )
{
  //if( !state )
  //{
  //   unsetStateFlag( PlayerStateFlag::NewAdventurer );
  //}
  //else
  //{
  //   setStateFlag( PlayerStateFlag::NewAdventurer );
  //}
  m_bNewAdventurer = state;
}

void Player::resetDiscovery()
{
  memset( m_discovery.data(), 0, m_discovery.size() );
}

void Player::setRewardFlag( Common::UnlockEntry unlockId )
{
  uint16_t index;
  uint8_t value;
  auto unlock = static_cast< uint16_t >( unlockId );
  Util::valueToFlagByteIndexValue( unlock, value, index );

  if( index >= m_unlocks.size() || ( m_unlocks[ index ] & value ) )
    return;

  m_unlocks[ index ] |= value;

  Network::Util::Packet::sendActorControlSelf( *this, getId(), SetRewardFlag, unlock, 1 );
}

void Player::fillRewardFlags()
{
  memset( m_unlocks.data(), 0xFF, m_unlocks.size() );
}

void Player::setBorrowAction( uint8_t slot, uint32_t action )
{
  if( slot >= Common::ARRSIZE_BORROWACTION )
    return;

  auto& borrowAction = getBorrowAction();
  borrowAction[ slot ] = action;
}

Player::BorrowAction& Player::getBorrowAction()
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  uint8_t classJobIndex = exdData.getRow< Excel::ClassJob >( static_cast<uint8_t>( getClass() ) )->data().WorkIndex;
  return m_borrowActions[ classJobIndex ];
}

const Player::PhysicalBonus& Player::getPhysicalBonus() const
{
  static const PhysicalBonus empty{};
  const auto job = Common::Service< Data::ExdData >::ref().getRow< Excel::ClassJob >( static_cast< uint8_t >( getClass() ) );
  if( !job || job->data().WorkIndex < 0 || job->data().WorkIndex >= m_physicalBonuses.size() )
    return empty;
  return m_physicalBonuses[ job->data().WorkIndex ];
}

void Player::refreshAttributes()
{
  calculateStats();
  Network::Util::Packet::sendBaseParams( *this );
  Network::Util::Packet::sendStatusUpdate( *this );
  Network::Util::Packet::sendHudParam( *this );
  if( getCharacterId() && !World::OfflineParty::isCompanion( getId() ) )
    updateDbClass();
}

bool Player::allocateAttribute( uint32_t jobId, uint32_t index, uint32_t amount )
{
  if( jobId != static_cast< uint8_t >( getClass() ) || !amount || index >= PhysicalBonus{}.size() ||
      getRole() == Role::None || getRole() == Role::Crafter || getRole() == Role::Gatherer )
    return false;
  auto& exd = Common::Service< Data::ExdData >::ref();
  auto job = exd.getRow< Excel::ClassJob >( jobId );
  if( !job || job->data().WorkIndex < 0 || job->data().WorkIndex >= m_physicalBonuses.size() )
    return false;
  auto& bonus = m_physicalBonuses[ job->data().WorkIndex ];
  auto growth = exd.getRow< Excel::ParamGrow >( getLevel() );
  if( !growth || amount > growth->data().PhysicalBonusLimit ||
      amount + bonus[ index ] > growth->data().PhysicalBonusLimit ||
      amount + std::accumulate( bonus.begin(), bonus.end(), 0u ) > growth->data().PhysicalBonus )
    return false;

  bonus[ index ] += static_cast< uint8_t >( amount );
  Network::Util::Packet::sendActorControlSelf( *this, getId(), SetPhysicalBonus, jobId, index, bonus[ index ] );
  refreshAttributes();
  return true;
}

bool Player::resetAttributes()
{
  const auto& points = getPhysicalBonus();
  if( std::none_of( points.begin(), points.end(), []( uint8_t value ) { return value != 0; } ) )
    return false;
  const auto id = static_cast< uint8_t >( getClass() );
  const auto job = Common::Service< Data::ExdData >::ref().getRow< Excel::ClassJob >( id );
  m_physicalBonuses[ job->data().WorkIndex ].fill( 0 );
  Network::Util::Packet::sendActorControlSelf( *this, getId(), ResetPhysicalBonus, id );
  refreshAttributes();
  return true;
}

void Player::learnSong( uint8_t songId, uint32_t itemId )
{
  uint16_t index;
  uint8_t value;
  Util::valueToFlagByteIndexValue( songId, value, index );

  m_orchestrion[ index ] |= value;
}

bool Player::hasReward( Common::UnlockEntry unlockId ) const
{
  uint16_t index;
  uint8_t value;
  Util::valueToFlagByteIndexValue( static_cast< uint16_t >( unlockId ), value, index );

  return index < m_unlocks.size() && ( m_unlocks[ index ] & value ) != 0;
}

bool Player::hasMount( uint32_t mountId ) const
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto mount = exdData.getRow< Excel::Mount >( mountId );

  if( !mount || mount->data().MountOrder == -1 || mount->data().Model == 0 )
    return false;

  uint16_t index;
  uint8_t value;
  Util::valueToFlagByteIndexValue( mount->data().MountOrder, value, index );

  return m_mountGuide[ index ] & value;
}

uint8_t Player::getLevel() const
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  uint8_t classJobIndex = exdData.getRow< Excel::ClassJob >( static_cast< uint8_t >( getClass() ) )->data().WorkIndex;
  return static_cast< uint8_t >( m_classArray[ classJobIndex ] );
}

void Player::setLevelSync( uint8_t level )
{
  m_levelSync = level;
  if( hasStatusEffect( 304 ) || hasStatusEffect( 807 ) || hasStatusEffect( 808 ) )
    World::Action::Arcanist::sync( *this );
}

uint8_t Player::getLevelForClass( Common::ClassJob classJobId ) const
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto pJob = exdData.getRow< Excel::ClassJob >( static_cast< uint8_t >( classJobId ) );
  if( !pJob || pJob->data().WorkIndex < 0 || pJob->data().WorkIndex >= m_classArray.size() )
    return 0;

  return static_cast< uint8_t >( m_classArray[ pJob->data().WorkIndex ] );
}

Common::ClassJob Player::getFirstClass() const
{
  return m_firstClass;
}

uint32_t Player::getCurrentExp() const
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  uint8_t classJobIndex = exdData.getRow< Excel::ClassJob >( static_cast< uint8_t >( getClass() ) )->data().WorkIndex;
  return m_expArray[ classJobIndex ];
}

void Player::setCurrentExp( uint32_t amount )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  uint8_t classJobIndex = exdData.getRow< Excel::ClassJob >( static_cast< uint8_t >( getClass() ) )->data().WorkIndex;
  m_expArray[ classJobIndex ] = amount;
}

bool Player::isInCombat() const
{
  return hasCondition( PlayerCondition::InCombat );
}

void Player::setClassJob( Common::ClassJob classJob )
{
  if( m_class != classJob )
  {
    if( summon().kind() )
      summon().dismiss( *this );
    removeStatusEffectById( { 304, 807, 808, 792, 166, 190, 298, 173, 174, 175, 176, 177, 178,
                              164, 165, 737, 738, 867, 868, 122, 128, 130, 133, 135, 137, 139, 865,
                              99, 100, 101, 103, 104, 105, 107, 108, 109, 110, 111, 112, 113,
                              488, 489, 490, 496, 497, 500, 501, 507, 614, 788, 790, 793, 794, 795, 796, 797 } );
    removeStatusEffectById( { 740, 742, 743, 744, 745, 746, 747, 749, 751, 752, 810, 811, 812, 813, 814,
                              815, 816, 817, 818, 839, 840, 841, 842, 845, 848, 851, 853, 855, 856, 857, 858, 862,
                              913, 914, 915, 916, 917, 918, 920, 921, 922, 923, 924, 925 } );
    m_reprisalUntil = 0;
    m_haymakerUntil = 0;
  }
  m_class = classJob;
}

void Player::setLevel( uint8_t level )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  uint8_t classJobIndex = exdData.getRow< Excel::ClassJob >( static_cast< uint8_t >( getClass() ) )->data().WorkIndex;
  m_classArray[ classJobIndex ] = level;
}

void Player::setLevelForClass( uint8_t level, Common::ClassJob classjob )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  uint8_t classJobIndex = exdData.getRow< Excel::ClassJob >( static_cast< uint8_t >( classjob ) )->data().WorkIndex;
  const auto previousLevel = static_cast< uint8_t >( m_classArray[ classJobIndex ] );

  // Transient players share character ID zero. Keep their unlocks in memory.
  if( m_classArray[ classJobIndex ] == 0 && getCharacterId() != 0 )
    insertDbClass( classJobIndex, level );

  m_classArray[ classJobIndex ] = level;

  Network::Util::Packet::sendActorControlSelf( *this, getId(), ClassJobUpdate, static_cast< uint8_t >( classjob ), getLevelForClass( classjob ) );

  Common::Service< World::WorldServer >::ref().playerEvents().jobLevelChanged.publish(
    { *this, classjob, previousLevel, level } );
}

uint32_t Player::getModelForSlot( Common::GearModelSlot slot )
{
  return m_modelEquip[ slot ];
}

uint64_t Player::getModelMainWeapon() const
{
  return m_modelMainWeapon;
}

uint64_t Player::getModelSubWeapon() const
{
  return m_modelSubWeapon;
}

uint64_t Player::getModelSystemWeapon() const
{
  return m_modelSystemWeapon;
}

uint8_t Player::getAetheryteMaskAt( uint8_t index ) const
{
  if( index >= sizeof( m_aetheryte ) )
    return 0;
  return m_aetheryte[ index ];
}

uint8_t Player::getBirthDay() const
{
  return m_birthDay;
}

uint8_t Player::getBirthMonth() const
{
  return m_birthMonth;
}

uint8_t Player::getGuardianDeity() const
{
  return m_guardianDeity;
}

uint8_t Player::getLookAt( uint8_t index ) const
{
  return m_customize[ index ];
}

void Player::setLookAt( uint8_t index, uint8_t value )
{
  m_customize[ index ] = value;
}

// spawn this player for pTarget
void Player::spawn( Entity::PlayerPtr pTarget )
{
  Logger::debug( "Spawning {0} for {1}", getName(), pTarget->getName() );
  auto spawnPacket = std::make_shared< PlayerSpawnPacket >( *this, *pTarget );
  server().queueForPlayer( pTarget->getCharacterId(), spawnPacket );
}

// despawn
void Player::despawn( Entity::PlayerPtr pTarget )
{
  const auto& pPlayer = pTarget;
  Logger::debug( "Despawning {0} for {1}", getName(), pTarget->getName() );

  pPlayer->freePlayerSpawnId( getId() );
}

uint64_t Player::getLastDBWrite() const
{
  return m_lastDBWrite;
}

void Player::setVoiceId( uint8_t voiceId )
{
  m_voice = voiceId;
}

void Player::setGrandCompany( uint8_t gc )
{
  m_gc = gc;
  if( gc == 0 || gc > m_gcRank.size() )
    return;
  if( m_gcRank[ gc - 1 ] == 0 )
    m_gcRank[ gc - 1 ] = 1;

  Network::Util::Packet::sendGrandCompany( *this );
}

void Player::setGrandCompanyRankAt( uint8_t index, uint8_t rank )
{
  if( m_change )
    m_change->remember( m_gcRank[ index ] );
  m_gcRank[ index ] = rank;
  Network::Util::Packet::sendGrandCompany( *this );
}

const Player::Condition& Player::getConditions() const
{
  return m_condition;
}

bool Player::hasCondition( PlayerCondition flag ) const
{
  return isServerCondition( flag ) && testCondition( m_condition, flag );
}

void Player::applyConditions( const Condition& next )
{
  if( m_condition == next )
    return;

  for( uint8_t i = 0; i < static_cast< uint8_t >( PlayerCondition::Count ); ++i )
  {
    const auto flag = static_cast< PlayerCondition >( i );
    if( testCondition( m_condition, flag ) != testCondition( next, flag ) )
      Logger::debug( "[Conditions] {} {}{}", getName(), testCondition( next, flag ) ? "+" : "-", i );
  }
  m_condition = next;
  Network::Util::Packet::sendCondition( *this );
}

void Player::setCondition( PlayerCondition flag )
{
  if( flag == PlayerCondition::Mounting56 )
    m_ownsRangeCondition = false;
  auto next = m_condition;
  writeCondition( next, flag, true );
  applyConditions( next );
}

void Player::setConditions( const std::vector< PlayerCondition >& flags )
{
  auto next = m_condition;
  for( auto flag : flags )
  {
    if( flag == PlayerCondition::Mounting56 )
      m_ownsRangeCondition = false;
    writeCondition( next, flag, true );
  }
  applyConditions( next );
}

void Player::removeCondition( PlayerCondition flag )
{
  auto next = m_condition;
  writeCondition( next, flag, false );
  applyConditions( next );
}

bool Player::isInCutscene() const
{
  return hasCondition( PlayerCondition::OccupiedInCutscene ) ||
         hasCondition( PlayerCondition::WatchingCutscene ) ||
         hasCondition( PlayerCondition::WatchingCutscene70 );
}

bool Player::isOccupiedByEvent() const
{
  return isInCutscene() || hasCondition( PlayerCondition::EventAction ) ||
         hasCondition( PlayerCondition::InNpcEvent ) || hasCondition( PlayerCondition::InQuestEvent ) ||
         hasCondition( PlayerCondition::TerritoryEvent ) || hasCondition( PlayerCondition::Occupied42 );
}

void Player::refreshEventConditions( bool freePlayer )
{
  using Handler = Event::EventHandler;
  auto next = m_condition;
  // Bit 56 is also named Mounting56. Only clear our own notification,
  // never a condition that was already present when the event started.
  constexpr auto rangeCondition = PlayerCondition::Mounting56;
  if( m_ownsRangeCondition )
    writeCondition( next, rangeCondition, false );
  m_ownsRangeCondition = false;
  // Only release conditions owned by event handlers. A regular cast or a duty
  // can outlive an event, as can a parent scene while a nested event finishes.
  for( auto flag : { PlayerCondition::EventAction, PlayerCondition::InNpcEvent, PlayerCondition::InQuestEvent,
                     PlayerCondition::TerritoryEvent, PlayerCondition::OccupiedInCutscene } )
    writeCondition( next, flag, false );

  for( const auto& [ id, pEvent ] : m_eventHandlerMap )
  {
    if( pEvent->isCutscene() )
      writeCondition( next, PlayerCondition::OccupiedInCutscene, true );

    if( pEvent->isEventAction() )
    {
      writeCondition( next, PlayerCondition::EventAction, true );
      continue;
    }

    if( isNonBlockingRange( *pEvent ) )
    {
      if( pEvent->hasPlayedScene() && !testCondition( next, rangeCondition ) )
      {
        writeCondition( next, rangeCondition, true );
        m_ownsRangeCondition = true;
      }
      continue;
    }

    // A log notification cannot provide an occupation for nested dialogue.
    if( pEvent->getEventType() == Handler::Nest &&
        std::any_of( m_eventHandlerMap.begin(), m_eventHandlerMap.end(), []( const auto& entry ) {
          return entry.second->getEventType() != Handler::Nest && !isNonBlockingRange( *entry.second );
        } ) )
      continue;

    auto flag = PlayerCondition::InNpcEvent;
    if( pEvent->getType() == Handler::Quest || pEvent->getType() == Handler::CustomTalk )
    {
      flag = PlayerCondition::InQuestEvent;
      if( pEvent->getType() == Handler::Quest && pEvent->getEventType() == Handler::EnterTerritory )
        flag = PlayerCondition::TerritoryEvent;
    }
    else if( ( pEvent->getType() == Handler::ICDirector ||
               pEvent->getType() == Handler::QuestBattleDirector ) &&
             ( pEvent->getEventType() == Handler::EnterTerritory ||
               pEvent->getEventType() == Handler::GameProgress ) )
    {
      flag = PlayerCondition::TerritoryEvent;
    }
    else if( ( pEvent->getType() == Handler::Opening &&
               pEvent->getEventType() == Handler::EnterTerritory ) ||
             pEvent->getType() == Handler::Aetheryte ||
             pEvent->getType() == Handler::Warp ||
             pEvent->getType() == Handler::GimmickAccessor ||
             pEvent->getType() == Handler::ChocoboTaxiStand ||
             pEvent->getType() == Handler::GuildOrderOfficer ||
             pEvent->getType() == Handler::BahamutGuide ||
             pEvent->getType() == Handler::InstanceContentGuide ||
             ( pEvent->getType() == Handler::QuestBattleDirector &&
               pEvent->getEventType() == Handler::Talk ) )
    {
      flag = PlayerCondition::InQuestEvent;
    }
    writeCondition( next, flag, true );
  }

  // A quest can hand control straight to a warp or the next event.
  if( !freePlayer && m_eventHandlerMap.empty() )
    writeCondition( next, PlayerCondition::InNpcEvent, true );

  applyConditions( next );
}

void Player::freePlayerSpawnId( uint32_t actorId, uint8_t ordinal )
{
  auto spawnId = m_actorSpawnIndexAllocator.freeUsedSpawnIndex( spawnKey( actorId, ordinal ) );

  // actor was never spawned for this player
  if( spawnId == m_actorSpawnIndexAllocator.getAllocFailId() )
    return;

  Network::Util::Packet::sendDeletePlayer( *this, ordinal ? INVALID_GAME_OBJECT_ID : actorId, spawnId );
}

Player::AetheryteList& Player::getAetheryteArray()
{
  return m_aetheryte;
}

/*! set homepoint */
void Player::setHomepoint( uint8_t aetheryteId )
{
  m_homePoint = aetheryteId;
  Network::Util::Packet::sendActorControlSelf( *this, getId(), SetHomepoint, aetheryteId );
}

/*! get homepoint */
uint8_t Player::getHomepoint() const
{
  return m_homePoint;
}

Player::ClassList& Player::getClassArray()
{
  return m_classArray;
}

Player::ExpList& Player::getExpArray()
{
  return m_expArray;
}

Player::HowToList& Player::getHowToArray()
{
  return m_howTo;
}

const Player::UnlockList& Player::getUnlockBitmask() const
{
  return m_unlocks;
}

const Player::OrchestrionList& Player::getOrchestrionBitmask() const
{
  return m_orchestrion;
}

void Player::setOrchestrionBitmask( const Player::OrchestrionList& orchestrion )
{
  m_orchestrion = orchestrion;
}

void Player::unlockMount( uint32_t mountId )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto mount = exdData.getRow< Excel::Mount >( mountId );

  if( mount->data().MountOrder == -1 )
    return;

  m_mountGuide[ mount->data().MountOrder / 8 ] |= ( 1 << ( mount->data().MountOrder % 8 ) );

  Network::Util::Packet::sendActorControlSelf( *this, getId(), SetMountBitmask, mount->data().MountOrder, 1 );
}

void Player::unlockCompanion( uint32_t companionId )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto companion = exdData.getRow< Excel::Companion >( companionId );

  //if( companion->data(). == -1 )
  //  return;
  
  uint16_t index;
  uint8_t value;
  Util::valueToFlagByteIndexValue( companionId, value, index );

  m_minionGuide[ index ] |= value;

  Network::Util::Packet::sendActorControlSelf( *this, getId(), LearnCompanion, companionId, 1 );
}

Player::MinionList& Player::getMinionGuideBitmask()
{
  return m_minionGuide;
}

Player::MountList& Player::getMountGuideBitmask()
{
  return m_mountGuide;
}

uint64_t Player::getCharacterId() const
{
  return m_characterId;
}

uint8_t Player::getVoiceId() const
{
  return m_voice;
}

uint8_t Player::getGc() const
{
  return m_gc;
}

const std::array< uint8_t, 3 >& Player::getGcRankArray() const
{
  return m_gcRank;
}

bool Player::isLoadingComplete() const
{
  return m_bLoadingComplete;
}

void Player::setLoadingComplete( bool bComplete )
{
  m_bLoadingComplete = bComplete;
}

void Player::setSearchInfo( uint8_t selectRegion, uint8_t selectClass, const char* searchMessage )
{
  m_searchSelectRegion = selectRegion;
  m_searchSelectClass = selectClass;
  memset( &m_searchMessage[ 0 ], 0, sizeof( m_searchMessage ) );
  std::strncpy( &m_searchMessage[ 0 ], searchMessage, sizeof( m_searchMessage ) - 1 );
  m_searchMessage[ sizeof( m_searchMessage ) - 1 ] = '\0';
}

const char* Player::getSearchMessage() const
{
  return &m_searchMessage[ 0 ];
}

uint8_t Player::getSearchSelectRegion() const
{
  return m_searchSelectRegion;
}

uint8_t Player::getSearchSelectClass() const
{
  return m_searchSelectClass;
}

void Player::updateHowtosSeen( uint32_t howToId )
{
  uint32_t index = howToId / 8;
  uint8_t bitIndex = howToId % 8;
  if( index >= m_howTo.size() )
    return;
  uint8_t value = 1 << bitIndex;
  m_howTo[ index ] |= value;
}

void Player::resetEnemyLetters()
{
  // Both full recordings cycle A..Z across pulls. Only a transfer clears
  // all previously displayed letters, including those of defeated enemies.
  if( !m_actorIdTohateSlotMap.empty() && isInCombat() )
  {
    removeCondition( PlayerCondition::InCombat );
    Network::Util::Packet::sendActorControl( *this, getId(), SetBattle, 0 );
  }
  for( uint8_t i = 0; i < LetterCount; ++i )
  {
    if( m_enemyLetters[ i ] )
    {
      Network::Util::Packet::sendActorControl( *this, getId(), SetHateLetter, i, Common::INVALID_GAME_OBJECT_ID );
    }
  }
  m_enemyLetters = {};
  m_nextLetter = 0;
  m_actorIdTohateSlotMap.clear();
  m_enmityDisplay = {};
}

void Player::hateListAdd( const BNpc& bnpc )
{
  // Keep excess attackers in combat without sending a slot past Z.
  if( !m_actorIdTohateSlotMap.emplace( bnpc.getId(), LetterCount ).second )
    return;
  Network::Util::Packet::sendHateList( *this );
  hateListLetterUpdate( bnpc );
}

void Player::hateListRemove( const BNpc& bnpc )
{
  if( m_actorIdTohateSlotMap.erase( bnpc.getId() ) )
    Network::Util::Packet::sendHateList( *this );
}

bool Player::hateListHasEntry( const BNpc& bnpc )
{
  return std::any_of( m_actorIdTohateSlotMap.begin(), m_actorIdTohateSlotMap.end(),
                     [ &bnpc ]( const auto& entry ) { return entry.first == bnpc.getId(); } );
}

std::vector< CharaPtr > Player::getHateList()
{
  std::vector< CharaPtr > hateList = {};
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( getTerritoryId() );
  if( !pZone )
    return hateList;
  
  for( const auto& entry : m_actorIdTohateSlotMap )
  {
    hateList.push_back( pZone->getActiveBNpcByEntityId( entry.first ) );
  }

  return hateList;
}

const std::map< uint32_t, uint8_t >& Player::getActorIdToHateSlotMap()
{
  return m_actorIdTohateSlotMap;
}

void Player::onMobAggro( const BNpc& bnpc )
{
  if( m_actorIdTohateSlotMap.count( bnpc.getId() ) )
    return;

  hateListAdd( bnpc );
  if( isInCombat() )
    return;

  setCondition( PlayerCondition::InCombat );
  Network::Util::Packet::sendActorControl( *this, getId(), SetBattle, 1 );
}

void Player::onMobDeaggro( const BNpc& bnpc )
{
  hateListRemove( bnpc );
  if( isInCombat() && m_actorIdTohateSlotMap.empty() )
  {
    removeCondition( PlayerCondition::InCombat );
    Network::Util::Packet::sendActorControl( *this, getId(), SetBattle, 0 );
  }
}

void Player::hateListLetterUpdate( const BNpc& bnpc )
{
  auto pos = m_actorIdTohateSlotMap.find( bnpc.getId() );
  if( pos == m_actorIdTohateSlotMap.end() || pos->second < LetterCount )
    return;
  auto slotsLeft = LetterCount;
  pos->second = assignEnemyLetter( bnpc.getId(), slotsLeft );
}

uint8_t Player::assignEnemyLetter( uint32_t enemyId, uint8_t& slotsLeft )
{
  // A party member can see the letter before entering the enemy's hate list.
  const auto it = std::find( m_enemyLetters.begin(), m_enemyLetters.end(), enemyId );
  if( it != m_enemyLetters.end() )
  {
    return static_cast< uint8_t >( it - m_enemyLetters.begin() );
  }

  while( slotsLeft )
  {
    --slotsLeft;
    const auto slot = m_nextLetter;
    m_nextLetter = ( slot + 1 ) % LetterCount;
    if( m_actorIdTohateSlotMap.count( m_enemyLetters[ slot ] ) )
    {
      continue;
    }
    m_enemyLetters[ slot ] = enemyId;
    Network::Util::Packet::sendActorControl( *this, getId(), SetHateLetter, slot, enemyId );
    return slot;
  }
  return LetterCount;
}

void Player::sendCallForHelp( uint32_t callerId, const std::vector< uint32_t >& helpers )
{
  // Scan A..Z at most once so a large group cannot overwrite its own letters.
  auto slotsLeft = LetterCount;
  assignEnemyLetter( callerId, slotsLeft );
  for( auto id : helpers )
  {
    assignEnemyLetter( id, slotsLeft );
  }
  Network::Util::Packet::sendActorControlSelf( *this, getId(), CallForHelp, callerId, static_cast< uint32_t >( helpers.size() ) );
}

bool Player::isLogin() const
{
  return m_bIsLogin;
}

void Player::setIsLogin( bool bIsLogin )
{
  m_bIsLogin = bIsLogin;
}

Player::TitleList& Player::getTitleList()
{
  return m_titleList;
}

uint16_t Player::getTitle() const
{
  return m_activeTitle;
}

void Player::addTitle( uint16_t titleId )
{
  uint16_t index;
  uint8_t value;
  Util::valueToFlagByteIndexValue( titleId, value, index );

  if( !titleId || index >= m_titleList.size() || ( m_titleList[ index ] & value ) != 0 )
  {
    return;
  }

  m_titleList[ index ] |= value;
  Network::Util::Packet::sendActorControl( *this, getId(), TitleGained, titleId );
}

void Player::setTitle( uint16_t titleId )
{
  uint16_t index;
  uint8_t value;
  Util::valueToFlagByteIndexValue( titleId, value, index );

  if( ( m_titleList[ index ] & value ) == 0 && titleId != 0 )   // Player doesn't have title and is not "no title" - bail
    return;

  m_activeTitle = titleId;
  Network::Util::Packet::sendActorControl( getInRangePlayerIds( true ), getId(), SetTitle, titleId );
}

const Player::AchievementData& Player::getAchievementData() const
{
  return m_achievementData;
}

void Player::setAchievementData( const Player::AchievementData& achievementData )
{
  m_achievementData = achievementData;
}

void Player::setMaxGearSets( uint8_t amount )
{
  m_equippedMannequin = amount;
  Network::Util::Packet::sendActorControlSelf( *this, getId(), SetMaxGearSets, m_equippedMannequin );
}

void Player::addGearSet()
{
  uint8_t amount = 1;

  if( getMaxGearSets() == 0 )
  {
    // unlock 5 gearsets the first time
    amount = 5;
    setRewardFlag( UnlockEntry::GearSets );
  }

  setMaxGearSets( getMaxGearSets() + amount );
}

uint8_t Player::getMaxGearSets() const
{
  return m_equippedMannequin;
}

void Player::setConfigFlags( uint16_t state )
{
  // todo: FFXIVIpcConfig flag is 16bits, are upper bytes ignored?
  m_configFlags = static_cast< uint8_t >( state & 0xFF );
  Network::Util::Packet::sendConfigFlags( *this );
}

uint8_t Player::getConfigFlags() const
{
  return m_configFlags;
}

void Player::setMount( uint32_t mountId )
{
  if( isAlive() && ( mountId || getStatus() == ActorStatus::Mounted ) )
  {
    setStatus( mountId ? ActorStatus::Mounted : ActorStatus::Idle );
  }
  m_mount = mountId;
  Network::Util::Packet::sendMount( *this );
}

void Player::setCompanion( uint8_t id )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();

  auto companion = exdData.getRow< Excel::Companion >( id );
  if( !companion )
    return;

  m_companionId = id;

  Network::Util::Packet::sendActorControl( getInRangePlayerIds( true ), getId(), ToggleCompanion, id );
}

uint8_t Player::getCurrentCompanion() const
{
  return m_companionId;
}

uint8_t Player::getCurrentMount() const
{
  return m_mount;
}

void Player::setPersistentEmote( uint32_t emoteId )
{
  m_emoteMode = emoteId;
}

uint32_t Player::getPersistentEmote() const
{
  return m_emoteMode;
}

const Player::PosePreferences& Player::getPosePreferences() const
{
  return m_posePreferences;
}

void Player::setPosePreference( uint32_t stance, uint32_t pose )
{
  if( isValidPose( stance, pose ) )
  {
    m_posePreferences[ stance ] = static_cast< uint8_t >( pose );
  }
}

bool Player::setActivePose( uint32_t stance, uint32_t pose )
{
  if( !isValidPose( stance, pose ) )
  {
    return false;
  }

  // Player spawns pack the stance and pose into the high and low nibbles.
  setPose( static_cast< uint8_t >( ( stance << 4 ) | pose ) );
  return true;
}

void Player::autoAttack( CharaPtr pTarget )
{
  auto pWeapon = getEquippedWeapon();
  if( !pWeapon || !pTarget || !isAlive() || !pTarget->isAlive() || hasAction() ||
      !isHostile( *pTarget ) || !canResolveAction( *pTarget, false ) ||
      hasStatusEffectByFlag( StatusEffectFlag::LockActions ) || hasStatusEffectByFlag( StatusEffectFlag::LockControl ) )
    return;

  const auto category = pWeapon->getCategory();
  const bool ranged = category == ItemUICategory::ArchersArm || category == ItemUICategory::MachinistsArm;
  const auto range = ( ranged ? 25.f : 3.f ) + pTarget->getRadius() + getRadius() * 0.5f;
  const auto distance = Common::Util::distance( getPos(), pTarget->getPos() );
  // Melee auto-attacks required facing the target until patch 3.4.
  if( distance > range || ( !ranged && distance > 0.01f && !isFacingTarget( *pTarget, 0.f ) ) )
    return;

  auto& actionMgr = Common::Service< World::Manager::ActionMgr >::ref();
  if( actionMgr.handleTargetedAction( *this, ranged ? 8 : 7, pTarget->getId(), 0 ) )
    setLastAttack( Common::Util::getTimeMs() );
}


/////////////////////////////
// Content Finder
/////////////////////////////
uint32_t Player::getCFPenaltyTimestamp() const
{
  return m_cfPenaltyUntil;
}

void Player::setCFPenaltyTimestamp( uint32_t timestamp )
{
  m_cfPenaltyUntil = timestamp;
}

uint32_t Player::getCFPenaltyMinutes() const
{
  auto currentTimestamp = Common::Util::getTimeSeconds();
  auto endTimestamp = getCFPenaltyTimestamp();

  // check if penalty timestamp already passed current time
  if( currentTimestamp > endTimestamp )
    return 0;

  auto deltaTime = endTimestamp - currentTimestamp;
  return static_cast< uint32_t > ( std::ceil( static_cast< float > ( deltaTime ) / 60 ) );
}

void Player::setCFPenaltyMinutes( uint32_t minutes )
{
  auto currentTimestamp = Common::Util::getTimeSeconds();
  setCFPenaltyTimestamp( currentTimestamp + minutes * 60 );
}

uint8_t Player::getOpeningSequence() const
{
  return m_openingSequence;
}

void Player::setOpeningSequence( uint8_t seq )
{
  m_openingSequence = seq;
}

uint16_t Player::getItemLevel() const
{
  return m_itemLevel;
}

/// Tells client to offset their eorzean time by given timestamp.
void Player::setEorzeaTimeOffset( uint64_t timestamp )
{
  // TODO: maybe change to persistent?
  auto packet = makeZonePacket< FFXIVIpcEorzeaTimeOffset >( getId() );
  packet->data().timestamp = timestamp;

  // Send to single player
  server().queueForPlayer( getCharacterId(), packet );
}

uint32_t Player::getPrevTerritoryTypeId() const
{
  return m_prevTerritoryTypeId;
}

void Player::setDirectorInitialized( bool isInitialized )
{
  m_directorInitialized = isInitialized;
}

bool Player::isDirectorInitialized() const
{
  return m_directorInitialized;
}

void Player::teleportQuery( uint16_t aetheryteId, bool useAetheryteTicket )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  // A failed replacement must not leave the previous quote spendable.
  clearTeleportQuery();
  if( !aetheryteId )
    return;
  auto targetAetheryte = exdData.getRow< Excel::Aetheryte >( aetheryteId );

  if( !targetAetheryte )
   return;

  auto fromTeri = exdData.getRow< Excel::TerritoryType >( getTerritoryTypeId() );
  if( !fromTeri )
    return; // teleport failed msg to player?

  auto fromAetheryte = exdData.getRow< Excel::Aetheryte >( fromTeri->data().Aetheryte );
  if( !fromAetheryte )
    return;
  // calculate cost - does not apply for favorite points or homepoints
  // if using aetheryte ticket, cost is 0
  auto cost = useAetheryteTicket ? 0 : static_cast< uint16_t > (
    ( std::sqrt( std::pow( fromAetheryte->data().CostPosX - targetAetheryte->data().CostPosX, 2 ) +
                 std::pow( fromAetheryte->data().CostPosY - targetAetheryte->data().CostPosY, 2 ) ) / 2 ) + 100 );

  // cap at 999 gil
  cost = std::min< uint16_t >( 999, cost );
  if( cost > 0 )
    cost = World::FcBonuses::reduce( cost, World::FcBonuses::value( *this, World::FcBonuses::Teleport ) );

  using Network::Util::Packet::sendActorControlSelf;
  if( getCurrency( Common::CurrencyType::Gil ) < cost )
  {
    sendActorControlSelf( *this, getId(), OnExecuteTelepo, static_cast< uint32_t >( TeleportResult::InsufficientGil ), aetheryteId );
    return;
  }

  withdrawTeleportInvitation();
  auto& query = m_teleportQuery;
  query.targetAetheryte = aetheryteId;
  query.cost = cost;
  query.useAetheryteTicket = useAetheryteTicket;
  query.origin = getTerritoryId();
  query.partyId = getPartyId();

  // Two words hold one result byte per physical party slot, low byte first.
  std::array< uint32_t, 2 > results{};
  auto party = Common::Service< PartyMgr >::ref().getParty( query.partyId );
  if( party && targetAetheryte->data().Telepo &&
      !Common::Service< TerritoryMgr >::ref().isHousingTerritory( targetAetheryte->data().TerritoryType ) )
  {
    const auto members = PartyMgr::getPartyMembers( *party );
    const auto visible = getInRangePlayerIds();
    for( size_t slot = 0; slot < members.size() && slot < query.guests.size(); ++slot )
    {
      const auto& member = members[ slot ];
      if( member.get() == this )
      {
        continue;
      }

      auto result = TeleportResult::Unavailable;
      if( member->getPartyId() == query.partyId && member->getTerritoryId() == query.origin &&
          visible.count( member->getCharacterId() ) )
      {
        result = member->teleportGuestStatus( aetheryteId );
        if( result == TeleportResult::Accepted )
        {
          query.guests[ slot ] = member->getId();
        }
      }
      results[ slot / 4 ] |= static_cast< uint32_t >( result ) << ( 8 * ( slot % 4 ) );
    }
  }

  sendActorControlSelf( *this, getId(), OnExecuteTelepo, 0, aetheryteId, results[ 0 ], results[ 1 ] );
}

Player::TeleportResult Player::teleportGuestStatus( uint16_t destination ) const
{
  if( !isConnected() || !isLoadingComplete() || isInCombat() || World::OfflineParty::isCompanion( getId() ) )
  {
    return TeleportResult::Unavailable;
  }
  if( destination >= m_aetheryte.size() * 8 || !isAetheryteRegistered( static_cast< uint8_t >( destination ) ) ||
      !hasReward( Common::UnlockEntry::Teleport ) )
  {
    return TeleportResult::NotAttuned;
  }
  if( !isAlive() )
  {
    return TeleportResult::Unconscious;
  }
  if( m_teleportQuery.targetAetheryte || m_teleportInvitation || hasCondition( PlayerCondition::BetweenAreas ) ||
      Common::Service< WarpMgr >::ref().hasPendingWarp( *this ) )
  {
    return TeleportResult::AlreadyTeleporting;
  }
  return TeleportResult::Accepted;
}

void Player::inviteTeleportParty( const Common::PlayerTeleportQuery& query )
{
  if( !query.partyId || query.partyId != getPartyId() ||
      std::none_of( query.guests.begin(), query.guests.end(), []( uint32_t id ) { return id != 0; } ) )
  {
    return;
  }

  auto party = Common::Service< PartyMgr >::ref().getParty( query.partyId );
  if( !party )
  {
    return;
  }

  const auto members = PartyMgr::getPartyMembers( *party );
  const auto sender = std::find_if( members.begin(), members.end(), [this]( const auto& member ) { return member.get() == this; } );
  if( sender == members.end() || members.size() > query.guests.size() )
  {
    return;
  }

  // Resolve the sender slot again after the cast. Only invite the original guests.
  const auto slot = static_cast< uint32_t >( sender - members.begin() );
  const auto visible = getInRangePlayerIds();
  for( const auto& member : members )
  {
    if( std::find( query.guests.begin(), query.guests.end(), member->getId() ) == query.guests.end() ||
        member->getPartyId() != query.partyId || member->getTerritoryId() != query.origin ||
        !visible.count( member->getCharacterId() ) ||
        member->teleportGuestStatus( query.targetAetheryte ) != TeleportResult::Accepted )
    {
      continue;
    }

    member->m_teleportInvitation = TeleportInvitation{ query.targetAetheryte, getId(), query.origin, query.partyId };
    Network::Util::Packet::sendActorControlSelf( *member, member->getId(), OnInvitationTelepo, 0, query.targetAetheryte, slot );
  }
}

void Player::answerTeleportInvitation( uint32_t answer )
{
  enum Answer : uint32_t
  {
    Accept = 0,
    Decline = 1
  };

  if( !m_teleportInvitation || ( answer != Accept && answer != Decline ) )
  {
    return;
  }
  const auto invitation = std::exchange( m_teleportInvitation, std::nullopt );
  if( answer == Decline )
  {
    return;
  }

  auto sender = Common::Service< PlayerMgr >::ref().getPlayer( invitation->sender );
  if( sender && sender->isConnected() && sender->getPartyId() == invitation->partyId &&
      getPartyId() == invitation->partyId && getTerritoryId() == invitation->origin &&
      teleportGuestStatus( invitation->destination ) == TeleportResult::Accepted &&
      Common::Service< WarpMgr >::ref().requestPlayerTeleport( *this, invitation->destination, 1 ) )
  {
    return;
  }

  Network::Util::Packet::sendActorControlSelf( *this, getId(), OnInvitationTelepo,
                                              static_cast< uint32_t >( TeleportResult::Unavailable ), invitation->destination );
}

void Player::withdrawTeleportInvitation( uint32_t leavingMember )
{
  if( !m_teleportInvitation ||
      ( leavingMember && leavingMember != getId() && leavingMember != m_teleportInvitation->sender ) )
  {
    return;
  }

  const auto invitation = std::exchange( m_teleportInvitation, std::nullopt );
  if( isConnected() )
  {
    Network::Util::Packet::sendActorControlSelf( *this, getId(), FinishTelepo,
                                                static_cast< uint32_t >( TeleportResult::Unavailable ), invitation->destination );
  }
}

Sapphire::Common::PlayerTeleportQuery Player::getTeleportQuery() const
{
  return m_teleportQuery;
}

void Player::clearTeleportQuery()
{
  m_teleportQuery = {};
}

uint8_t Player::getNextObjSpawnIndexForActorId( uint32_t actorId )
{
  auto index = m_objSpawnIndexAllocator.getNextFreeSpawnIndex( actorId );

  if( index == m_objSpawnIndexAllocator.getAllocFailId() )
  {
    Logger::warn( "Failed to spawn EObj#{0} for Player#{1} - no remaining spawn indexes available. "
                  "Consider lowering InRangeDistance in world config.",
                  actorId, getId() );

    PlayerMgr::sendUrgent( *this, "Failed to spawn EObj#{0} for you - no remaining spawn slots. See world log.", actorId );

    return index;
  }

  return index;
}

void Player::setDyeingInfo( uint32_t itemToDyeContainer, uint32_t itemToDyeSlot, uint32_t dyeBagContainer, uint32_t dyeBagSlot )
{
  m_dyeingInfo.itemToDyeContainer = itemToDyeContainer;
  m_dyeingInfo.itemToDyeSlot = itemToDyeSlot;
  m_dyeingInfo.dyeBagContainer = dyeBagContainer;
  m_dyeingInfo.dyeBagSlot = dyeBagSlot;
}

void Player::dyeItemFromDyeingInfo()
{
  uint32_t itemToDyeContainer = m_dyeingInfo.itemToDyeContainer;
  uint32_t itemToDyeSlot = m_dyeingInfo.itemToDyeSlot;
  uint32_t dyeBagContainer = m_dyeingInfo.dyeBagContainer;
  uint32_t dyeBagSlot = m_dyeingInfo.dyeBagSlot;

  auto itemToDye = getItemAt( itemToDyeContainer, itemToDyeSlot );
  auto dyeToUse = getItemAt( dyeBagContainer, dyeBagSlot );

  if( !itemToDye || !dyeToUse )
    return;

  if( !removeItem( dyeToUse->getId() ) )
    return;

  uint32_t stainColorID = dyeToUse->getAdditionalData();
  bool shouldDye = stainColorID != 0;
  bool invalidateGearSet = stainColorID != itemToDye->getStain();
  itemToDye->setStain( stainColorID );

  insertInventoryItem( static_cast< Sapphire::Common::InventoryType >( itemToDyeContainer ), static_cast< uint16_t >( itemToDyeSlot ), itemToDye );
  writeItem( itemToDye );

  Network::Util::Packet::sendActorControlSelf( *this, getId(), DyeMsg, itemToDye->getId(), shouldDye, invalidateGearSet );
}

void Player::setGlamouringInfo( uint32_t itemToGlamourContainer, uint32_t itemToGlamourSlot, uint32_t glamourBagContainer, uint32_t glamourBagSlot, bool shouldGlamour )
{
  m_glamouringInfo.itemToGlamourContainer = itemToGlamourContainer;
  m_glamouringInfo.itemToGlamourSlot = itemToGlamourSlot;
  m_glamouringInfo.glamourBagContainer = glamourBagContainer;
  m_glamouringInfo.glamourBagSlot = glamourBagSlot;
  m_glamouringInfo.shouldGlamour = shouldGlamour;
}

void Player::glamourItemFromGlamouringInfo()
{
  auto& playerMgr = Service< World::Manager::PlayerMgr >::ref();

  uint32_t itemToGlamourContainer = m_glamouringInfo.itemToGlamourContainer;
  uint32_t itemToGlamourSlot = m_glamouringInfo.itemToGlamourSlot;
  uint32_t glamourBagContainer = m_glamouringInfo.glamourBagContainer;
  uint32_t glamourBagSlot = m_glamouringInfo.glamourBagSlot;
  bool shouldGlamour = m_glamouringInfo.shouldGlamour;

  Network::Util::Packet::sendCondition( *this );

  auto itemToGlamour = getItemAt( itemToGlamourContainer, itemToGlamourSlot );
  auto glamourToUse = getItemAt( glamourBagContainer, glamourBagSlot );
  //auto prismToUse = getItemAt( glamourBagContainer, glamourBagSlot );

  if( !itemToGlamour || ( shouldGlamour && !glamourToUse ) )
    return;

  //if( !removeItem( prismToUse->getId() ) )
  //  return;

  uint32_t patternID = itemToGlamour->getPattern();
  bool invalidateGearSet = shouldGlamour ? patternID != glamourToUse->getId() : true;

  if( shouldGlamour )
  {
    itemToGlamour->setPattern( glamourToUse->getId() );
    itemToGlamour->setStain( glamourToUse->getStain() );
  }
  else
  {
    itemToGlamour->setPattern( 0 );
    itemToGlamour->setStain( 0 );
  }

  itemToGlamour->setGlamModelIds();

  insertInventoryItem( static_cast< Sapphire::Common::InventoryType >( itemToGlamourContainer ), static_cast< uint16_t >( itemToGlamourSlot ), itemToGlamour );
  writeItem( itemToGlamour );

  if( shouldGlamour )
    Network::Util::Packet::sendActorControlSelf( *this, getId(), GlamourCastMsg, itemToGlamour->getId(), glamourToUse->getId(), invalidateGearSet );
  else
    Network::Util::Packet::sendActorControlSelf( *this, getId(), GlamourRemoveMsg, itemToGlamour->getId(), invalidateGearSet );
}

void Player::resetObjSpawnIndex()
{
  m_objSpawnIndexAllocator.freeAllSpawnIndexes();
}

void Player::freeObjSpawnIndexForActorId( uint32_t actorId )
{
  auto spawnId = m_objSpawnIndexAllocator.freeUsedSpawnIndex( actorId );

  // obj was never spawned for this player
  if( spawnId == m_objSpawnIndexAllocator.getAllocFailId() )
    return;

  Network::Util::Packet::sendDeleteObject( *this, spawnId );
}

bool Player::isObjSpawnIndexValid( uint8_t index )
{
  return m_objSpawnIndexAllocator.isSpawnIndexValid( index );
}

void Player::setOnEnterEventDone( bool isDone )
{
  m_onEnterEventDone = isDone;
}

bool Player::isOnEnterEventDone() const
{
  return m_onEnterEventDone;
}

void Player::setLandFlags( uint8_t flagSlot, uint32_t landFlags, Common::LandIdent ident )
{
  auto& server = Common::Service< World::WorldServer >::ref();

  m_charaLandData[ flagSlot ].landId = ident;
  m_charaLandData[ flagSlot ].landId.worldId = static_cast< int16_t >( server.getWorldId() );
  m_charaLandData[ flagSlot ].landFlags = landFlags;
}

Sapphire::Common::HuntingLogEntry& Player::getHuntingLogEntry( uint8_t index )
{
  assert( index < m_huntingLogEntries.size() );
  return m_huntingLogEntries[ index ];
}

void Player::setActiveLand( uint8_t land, uint8_t ward )
{
  m_activeLand.plot = land;
  m_activeLand.ward = ward;
}

Sapphire::Common::ActiveLand Player::getActiveLand() const
{
  return m_activeLand;
}

bool Player::hasQueuedAction() const
{
  return m_pQueuedAction != nullptr;
}

void Player::setQueuedAction( Sapphire::World::Action::ActionPtr pAction )
{
  m_pQueuedAction = std::move( pAction ); // overwrite previous queued action if any
}

void Player::setLastActionTick( uint64_t tick )
{
  m_lastActionTick = tick;
}

uint64_t Player::getLastActionTick() const
{
  return m_lastActionTick;
}

void Player::setRecastGroup( uint8_t index, float time )
{
  if( index >= m_recastEnd.size() || time < 0.f )
    return;

  m_recastEnd[ index ] = Common::Util::getTimeMs() + static_cast< uint64_t >( std::round( time * 1000.f ) );
  m_recastMax[ index ] = time;
}

float Player::getRecastGroup( uint8_t index ) const
{
  const auto now = Common::Util::getTimeMs();
  if( index >= m_recastEnd.size() || now >= m_recastEnd[ index ] )
    return 0.f;

  return static_cast< float >( m_recastEnd[ index ] - now ) / 1000.f;
}

std::array< float, 80 > Player::getRecastGroups() const
{
  std::array< float, 80 > remaining{};
  for( uint8_t i = 0; i < remaining.size(); ++i )
    remaining[ i ] = getRecastGroup( i );

  return remaining;
}

const std::array< float, 80 >& Player::getRecastGroupsMax() const
{
  return m_recastMax;
}

void Player::resetRecastGroups()
{
  m_recastEnd.fill( 0 );
  m_recastMax.fill( 0.f );
  Network::Util::Packet::sendRecastGroups( *this );
}

void Player::processActions()
{
  // An event callback can install a new action during update.
  auto pAction = m_pCurrentAction;
  if( !pAction )
    return;

  if( pAction->update() && pAction == m_pCurrentAction )
  {
    if( pAction->isInterrupted() && pAction->getInterruptType() != Common::ActionInterruptType::DamageInterrupt )
      m_pQueuedAction = nullptr;
    m_pCurrentAction = nullptr;

    if( hasQueuedAction() )
    {
      PlayerMgr::sendDebug( *this, "Queued skill start: {0}", m_pQueuedAction->getId() );
      m_pQueuedAction->prepareSpellCast();
      if( m_pQueuedAction->hasCastTime() )
        setCurrentAction( m_pQueuedAction );
      m_pQueuedAction->start();
      m_pQueuedAction = nullptr;
    }
  }
}

uint64_t Player::getPartyId() const
{
  return m_partyId;
}

void Player::setPartyId( uint64_t partyId )
{
  if( m_partyId == partyId )
    return;
  clearTargetMarks();
  m_partyId = partyId;
  for( const auto& enemy : m_inRangeBNpc )
    if( enemy && enemy->getTriggerOwnerId() == getId() )
      enemy->sendQuestClaim();
}

void Player::sendTargetMark( uint32_t sender, uint32_t slot )
{
  const auto actor = m_targetMarks[ slot ];
  Network::Util::Packet::sendActorControlTarget( *this, getId(), ReceiveMarking, slot, sender,
                                                 0, 0, actor ? actor : INVALID_GAME_OBJECT_ID );
}

void Player::applyTargetMark( uint32_t sender, uint32_t index, uint32_t target )
{
  if( target )
  {
    for( uint32_t slot = 0; slot < m_targetMarks.size(); ++slot )
    {
      if( slot != index && m_targetMarks[ slot ] == target )
      {
        m_targetMarks[ slot ] = 0;
        sendTargetMark( INVALID_GAME_OBJECT_ID, slot );
      }
    }
  }

  m_targetMarks[ index ] = target;
  sendTargetMark( sender, index );
}

bool Player::markTarget( uint32_t index, uint64_t target )
{
  if( index >= m_targetMarks.size() || target > UINT32_MAX )
    return false;
  const auto actor = target == INVALID_GAME_OBJECT_ID ? 0u : static_cast< uint32_t >( target );
  if( !target || ( actor && !lookupTargetById( actor, true ) ) )
    return false;

  if( getPartyId() )
  {
    auto party = Common::Service< PartyMgr >::ref().getParty( getPartyId() );
    auto leader = party ? Common::Service< PlayerMgr >::ref().findPlayer( party->LeaderId ) : nullptr;
    if( leader && leader->getTerritoryId() != getTerritoryId() )
    {
      // The client has already moved the sign. Restore the affected slots without announcing a new mark.
      for( uint32_t slot = 0; slot < m_targetMarks.size(); ++slot )
      {
        if( slot == index || ( actor && m_targetMarks[ slot ] == actor ) )
        {
          sendTargetMark( INVALID_GAME_OBJECT_ID, slot );
        }
      }
      Network::Util::Packet::sendActorControlSelf( *this, getId(), ReceiveMarkingError );
      return false;
    }
  }

  applyTargetMark( getId(), index, actor );
  if( getPartyId() )
  {
    auto zone = Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( getTerritoryId() );
    if( zone )
      for( const auto& [ id, member ] : zone->getPlayers() )
        if( id != getId() && member->getPartyId() == getPartyId() )
          member->applyTargetMark( getId(), index, actor );
  }
  return true;
}

void Player::clearTargetMarks( uint32_t removedId )
{
  for( uint32_t slot = 0; slot < m_targetMarks.size(); ++slot )
    if( m_targetMarks[ slot ] && ( !removedId || m_targetMarks[ slot ] == removedId ) )
      applyTargetMark( INVALID_GAME_OBJECT_ID, slot, 0 );
}

Player::FriendListIDVec& Player::getFriendListId()
{
  return m_friendList;
}

Player::FriendListDataVec& Player::getFriendListData()
{
  return m_friendInviteList;
}

Player::FriendListIDVec& Player::getBlacklistId()
{
  return m_blacklist;
}

void Player::setFalling( bool state, const Common::Vector3& pos, bool ignoreDamage )
{
  bool isFalling = m_falling;
  auto initialPos = m_initialFallPos;

  // update internal values - only use scoped values for old state
  m_falling = state;
  m_initialFallPos = pos;

  if( ignoreDamage )
    return;

  // if the player is currently falling and new state is grounded - calc and apply fall dmg
  if( isFalling && !state )
  {
    // calc height difference
    auto fallHeight = initialPos.y - pos.y;

    // if we've hit the breakpoint in fall damage (min: 10y)
    if( fallHeight >= 10.f )
    {
      // calculate how much damage to deal out (max. 30y : 100%)
      float deltaMax = std::min( fallHeight, 30.f );

      // get hp percentage starting from 0.1, increasing to 100% at max height
      float hpPer = std::min( 0.1f + ( deltaMax - 10.f ) / 20.f, 1.f );

      auto damage = static_cast< uint32_t >( getMaxHp() * hpPer );
      if( ( getClass() == ClassJob::Rogue || getClass() == ClassJob::Ninja ) && getEffectiveLevel() >= 14 )
        damage = damage * 90 / 100;

      // check if player has aggro - if not, player should "live"
      if( m_actorIdTohateSlotMap.empty() )
      {
        // "trick" client into thinking we took more damage than internally passed to takeDamage, if > playerHp
        uint32_t surviveDamage = damage;

        if( surviveDamage >= getHp() )
        {
          surviveDamage = ( getHp() - 1 );
        }

        takeDamage( surviveDamage, false );
      }
      else
      {
        // no mercy on hated players
        takeDamage( damage, false );
      }
      Network::Util::Packet::sendActorControl( getInRangePlayerIds( true ), getId(), SetFallDamage, damage );
      // todo: this used to work without refreshing the entire UI state
      // does 3.x use some sort of fall integrity?
      Network::Util::Packet::sendHudParam( *this );
    }
  }
}

bool Player::isFalling() const
{
  return m_falling;
}

void Entity::Player::setRunning( bool isRunning )
{
  m_running = isRunning;
}

bool Entity::Player::isRunning() const
{
  return m_running;
}


void Player::setLastPcSearchResult( std::vector< uint32_t > result )
{
  m_lastPcSearch = std::move( result );
}

std::vector< uint32_t >& Player::getLastPcSearchResult()
{
  return m_lastPcSearch;
}

const Vector3& Player::getPrevPos() const
{
  return m_prevPos;
}

float Player::getPrevRot() const
{
  return m_prevRot;
}

bool Player::isConnected() const
{
  return m_bIsConnected;
}

void Player::setConnected( bool isConnected )
{
  m_bIsConnected = isConnected;

  // PlayerMgr can reuse the same player after logout. Clear the old status before spawning.
  if( isConnected )
  {
    const auto offline = 1ULL << static_cast< uint8_t >( OnlineStatus::Offline );
    m_onlineStatus &= ~offline;
    m_onlineStatusCustom &= ~offline;
  }
}

bool Player::setInstanceReturn( uint32_t popRangeId )
{
  auto pRange = Common::Service< InstanceObjectCache >::ref().getPopRangeInfo( popRangeId );
  if( !pRange )
    return false;

  auto& mgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  // A story clear can lead into a private area that has not been visited yet.
  auto pDestination = mgr.findOrCreateTerritoryByTypeId( pRange->m_territoryTypeId );
  if( !pDestination )
    return false;

  m_prevTerritoryTypeId = pRange->m_territoryTypeId;
  m_prevTerritoryId = pDestination->getGuId();
  m_prevPos = pRange->m_pos;
  m_prevRot = pRange->m_rotation;
  return true;
}

void Player::updatePrevTerritory()
{
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();

  if( teriMgr.isDefaultTerritory( getTerritoryTypeId() ) || teriMgr.isHousingTerritory( getTerritoryTypeId() ) )
  {
    m_prevTerritoryTypeId = getTerritoryTypeId();
    m_prevTerritoryId = getTerritoryId();
    m_prevPos = m_pos;
    m_prevRot = m_rot;
  }
}

const CharaLandData& Entity::Player::getCharaLandData( Common::LandFlagsSlot slot ) const
{
  return m_charaLandData[ slot ];
}

void Entity::Player::setPos( const Common::Vector3& pos, bool broadcastUpdate, bool sendPacketToSelf )
{
  setPos( pos.x, pos.y, pos.z, broadcastUpdate, sendPacketToSelf );
}

void Entity::Player::setPos( float x, float y, float z, bool broadcastUpdate, bool sendPacketToSelf )
{
  if( hasStatusEffect( 848 ) && ( x != getPos().x || y != getPos().y || z != getPos().z ) )
    removeSingleStatusEffectById( 848 );
  Chara::setPos( x, y, z, broadcastUpdate );

  auto observers = getInRangePlayerIds();
  if( !observers.empty() )
    server().queueForPlayers( observers, makeWarp( getId(), WARP_TYPE_NON, getPos(), getRot() ) );
  if( sendPacketToSelf )
    server().queueForPlayer( getCharacterId(), makeSelfWarp( *this, WARP_TYPE_NON, getPos(), getRot() ) );
}
