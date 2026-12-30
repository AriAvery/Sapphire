#include <Util/Util.h>
#include <Util/UtilMath.h>
#include <Network/PacketContainer.h>
#include <Exd/ExdData.h>
#include <algorithm>
#include <utility>
#include <Network/CommonActorControl.h>
#include <Network/PacketWrappers/EffectPacket1.h>
#include <Logging/Logger.h>

#include <ForwardsCommon.h>
#include "Action/Action.h"
#include "Action/NpcTiming.h"

#include "Territory/Territory.h"
#include "Territory/Dungeon.h"
#include "Territory/InstanceContent.h"

#include "Network/GameConnection.h"
#include "Network/PacketWrappers/ActorControlPacket.h"
#include "Network/PacketWrappers/ActorControlTargetPacket.h"
#include "Network/PacketWrappers/NpcSpawnPacket.h"
#include "Network/PacketWrappers/MoveActorPacket.h"
#include "Network/PacketWrappers/WarpPacket.h"
#include "Network/Util/PacketUtil.h"

#include "Navi/NaviProvider.h"

#include "Math/CalcStats.h"

#include "WorldServer.h"
#include "xiv_offline/OfflineMode.h"
#include "xiv_offline/Palace.h"
#include "xiv_offline/OfflineRules.h"
#include "xiv_offline/MonsterRewards.h"
#include "xiv_offline/OfflineParty.h"
#include "xiv_offline/LivingWorld.h"
#include "Quest/BattleLeve.h"
#include "Session.h"
#include "Chara.h"
#include "BNpc.h"

#include "Common.h"

#include <Manager/TerritoryMgr.h>
#include <Manager/FateMgr.h>
#include <Random/RNGMgr.h>
#include <StatusEffect/StatusEffect.h>
#include <Manager/InventoryMgr.h>
#include <Manager/LootTableMgr.h>
#include <Manager/PlayerMgr.h>
#include <Manager/TaskMgr.h>
#include <Manager/MgrUtil.h>
#include <Manager/ActionMgr.h>
#include <Task/RemoveBNpcTask.h>
#include <Task/FadeBNpcTask.h>
#include <Task/DelayedEmnityTask.h>
#include <Task/ActionIntegrityTask.h>
#include <Task/LootBNpcTask.h>
#include <Service.h>

#include <Action/Action.h>
#include <AI/GambitRule.h>
#include <AI/GambitPack.h>
#include <AI/GambitTargetCondition.h>
#include <AI/Fsm/StateMachine.h>
#include <AI/Fsm/Condition.h>
#include <AI/Fsm/StateIdle.h>
#include <AI/Fsm/StateRoam.h>
#include <AI/Fsm/StateCombat.h>
#include <AI/Fsm/StateRetreat.h>
#include <AI/Fsm/StateDead.h>
#include <AI/Fsm/StateFollowPath.h>
#include <AI/Fsm/StateResumePath.h>
#include <AI/TargetHelper.h>

#include <AI/Controller/Controller.h>
#include <AI/Controller/BNpcOverworldController.h>

using namespace Sapphire;
using namespace Sapphire::World;
using namespace Sapphire::Common;
using namespace Sapphire::Entity;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::Network::ActorControl;
using namespace Sapphire::World::Manager;

namespace
{
  std::shared_ptr< Excel::ExcelStruct< Excel::ModelSkeleton > > movementSkeleton( Data::ExdData& data, uint16_t modelId )
  {
    auto model = data.getRow< Excel::ModelChara >( modelId );
    if( !model )
      return nullptr;

    // Demihumans and monsters use separate ModelSkeleton row ranges.
    const auto& row = model->data();
    return data.getRow< Excel::ModelSkeleton >( row.SkeletonId + ( row.ModelType == 2 ? 10000 : 0 ) );
  }
}

BNpc::BNpc() : Npc( ObjKind::BattleNpc ), m_flags( 0 )
{
}

BNpc::BNpc( uint32_t id, std::shared_ptr< Common::BNpcCacheEntry > pInfo, const Territory& zone ) : Npc(
                                                                                                            ObjKind::BattleNpc )
{
  m_id = id;
  m_pInfo = pInfo;
  m_layoutId = pInfo->instanceId;

  m_aggressionMode = pInfo->ActiveType;

  m_displayFlags = 0;
  m_weaponMain = 0;
  m_weaponSub = 0;
  m_pose = 0;

  m_bNpcNameId = pInfo->NameId;
  m_bNpcBaseId = pInfo->BaseId;

  m_pos.x = pInfo->x;
  m_pos.y = pInfo->y;
  m_pos.z = pInfo->z;
  m_lastPos = m_pos;
  m_rot = pInfo->rotation;
  m_level = pInfo->Level <= 0 ? 1 : pInfo->Level;
  m_invincibilityType = InvincibilityNone;
  m_currentStance = Common::Stance::Passive;
  m_boundInstanceId = pInfo->BoundInstanceID;
  m_flags = 0;
  m_rank = pInfo->BNPCRankId;

  m_senseData = pInfo->baseData;

  // Striking Dummy
  if( pInfo->NameId == 541 )
    m_invincibilityType = Common::InvincibilityRefill;

  auto& exdData = Common::Service< Data::ExdData >::ref();

  auto bNpcBaseData = exdData.getRow< Excel::BNpcBase >( m_bNpcBaseId );
  if( !bNpcBaseData )
  {
    Logger::debug( "BNpcBase#{0} not found in exd data!", m_bNpcBaseId );
    return;
  }

  m_modelChara = bNpcBaseData->data().Model;
  m_enemyType = bNpcBaseData->data().Battalion;

  if( pInfo->WanderingRange == 0 || pInfo->BoundInstanceID != 0 )
    setFlag( NoRoam | Immobile );

  m_class = ClassJob::Gladiator;

  m_territoryTypeId = zone.getTerritoryTypeId();
  m_territoryId = zone.getGuId();

  m_spawnPos = m_pos;
  m_spawnRot = pInfo->rotation;

  m_timeOfDeath = 0;
  m_targetId = Common::INVALID_GAME_OBJECT_ID64;

  m_maxHp = 500;
  m_hp = m_maxHp;

  if( m_level <= BnpcBaseHp.size() )
    m_maxHp = BnpcBaseHp[ m_level - 1 ];

  m_state = BNpcState::Idle;
  m_status = ActorStatus::Idle;

  m_bnpcType = BNpcType::Enemy;

  memset( m_customize, 0, sizeof( m_customize ) );
  memset( m_modelEquip, 0, sizeof( m_modelEquip ) );


  m_radius = bNpcBaseData->data().Scale;
  m_baseScale = bNpcBaseData->data().Scale;
  if( bNpcBaseData->data().Customize != 0 )
  {
    auto bnpcCustom = exdData.getRow< Excel::BNpcCustomize >( bNpcBaseData->data().Customize );
    if( bnpcCustom )
    {
      memcpy( m_customize, reinterpret_cast< char* >( &bnpcCustom->data() ), sizeof( m_customize ) );
    }
  }

  if( bNpcBaseData->data().Equipment != 0 )
  {
    auto bnpcEquip = exdData.getRow< Excel::NpcEquip >( bNpcBaseData->data().Equipment );
    if( bnpcEquip )
    {
      m_weaponMain = bnpcEquip->data().WeaponModel;
      m_weaponSub = bnpcEquip->data().SubWeaponModel;
      memcpy( m_modelEquip, reinterpret_cast< char* >( bnpcEquip->data().Equip ), sizeof( m_modelEquip ) );
    }
  }

  if( auto modelSkeleton = movementSkeleton( exdData, m_modelChara ) )
  {
    m_radius = modelSkeleton->data().Radius * m_baseScale;
    m_walkSpeed = modelSkeleton->data().WalkSpeed;
    m_runSpeed = modelSkeleton->data().RunSpeed;
  }

  // todo: is this actually good?
  m_naviTargetReachedDistance = m_radius;

  calculateStats();
  resetMp();

  //if( m_bnpcType == BNpcType::Friendly )
  //  m_maxHp *= 5;
}

BNpc::BNpc( uint32_t id, std::shared_ptr< Common::BNpcCacheEntry > pInfo, const Territory& zone, uint32_t hp,
            Common::BNpcType type ) : Npc( ObjKind::BattleNpc )
{
  m_id = id;
  m_pInfo = pInfo;
  m_layoutId = pInfo->instanceId;

  m_aggressionMode = pInfo->ActiveType;

  m_displayFlags = 0;
  m_weaponMain = 0;
  m_weaponSub = 0;
  m_pose = 0;

  m_bNpcNameId = pInfo->NameId;
  m_bNpcBaseId = pInfo->BaseId;

  m_pos.x = pInfo->x;
  m_pos.y = pInfo->y;
  m_pos.z = pInfo->z;
  m_lastPos = m_pos;
  m_rot = pInfo->rotation;
  m_level = pInfo->Level <= 0 ? 1 : pInfo->Level;
  m_invincibilityType = InvincibilityNone;
  m_currentStance = Common::Stance::Passive;
  m_boundInstanceId = pInfo->BoundInstanceID;
  m_flags = 0;
  m_rank = pInfo->BNPCRankId;

  m_senseData = pInfo->baseData;

  m_territoryTypeId = zone.getTerritoryTypeId();
  m_territoryId = zone.getGuId();

  if( pInfo->WanderingRange == 0 || pInfo->BoundInstanceID != 0 )
    setFlag( Immobile | NoRoam );

  auto& exdData = Common::Service< Data::ExdData >::ref();

  auto bNpcBaseData = exdData.getRow< Excel::BNpcBase >( m_bNpcBaseId );
  if( !bNpcBaseData )
  {
    Logger::debug( "BNpcBase#{0} not found in exd data!", m_bNpcBaseId );
    return;
  }

  m_modelChara = bNpcBaseData->data().Model;
  m_enemyType = bNpcBaseData->data().Battalion;

  m_class = ClassJob::Gladiator;

  m_spawnPos = m_pos;
  m_spawnRot = pInfo->rotation;

  m_timeOfDeath = 0;
  m_targetId = Common::INVALID_GAME_OBJECT_ID64;

  m_maxHp = hp;
  m_hp = m_maxHp;

  m_state = BNpcState::Idle;
  m_status = ActorStatus::Idle;

  m_bnpcType = type;

  memset( m_customize, 0, sizeof( m_customize ) );
  memset( m_modelEquip, 0, sizeof( m_modelEquip ) );


  m_radius = bNpcBaseData->data().Scale;
  m_baseScale = bNpcBaseData->data().Scale;
  if( bNpcBaseData->data().Customize != 0 )
  {
    auto bnpcCustom = exdData.getRow< Excel::BNpcCustomize >( bNpcBaseData->data().Customize );
    if( bnpcCustom )
    {
      memcpy( m_customize, reinterpret_cast< char* >( &bnpcCustom->data() ), sizeof( m_customize ) );
    }
  }

  if( bNpcBaseData->data().Equipment != 0 )
  {
    auto bnpcEquip = exdData.getRow< Excel::NpcEquip >( bNpcBaseData->data().Equipment );
    if( bnpcEquip )
    {
      m_weaponMain = bnpcEquip->data().WeaponModel;
      m_weaponSub = bnpcEquip->data().SubWeaponModel;
      memcpy( m_modelEquip, reinterpret_cast< char* >( bnpcEquip->data().Equip ), sizeof( m_modelEquip ) );
    }
  }

  if( auto modelSkeleton = movementSkeleton( exdData, m_modelChara ) )
  {
    m_radius = modelSkeleton->data().Radius * m_baseScale;
    m_walkSpeed = modelSkeleton->data().WalkSpeed;
    m_runSpeed = modelSkeleton->data().RunSpeed;
  }

  // todo: is this actually good?
  m_naviTargetReachedDistance = m_radius;

  calculateStats();
  resetMp();
}

BNpc::~BNpc()
{
  detachController();
}

World::AI::Controller::Controller* BNpc::getController()
{
  return m_pController.get();
}

bool BNpc::setController( World::AI::Controller::ControllerUPtr pController )
{
  if( m_controllerInitialized || !pController )
    return false;

  m_pController = std::move( pController );
  return true;
}

void BNpc::detachController()
{
  if( m_pController && m_controllerInitialized )
    m_pController->onDetach();

  m_controllerInitialized = false;
  m_pController.reset();
}

uint8_t BNpc::getAggressionMode() const
{
  return m_aggressionMode;
}

float BNpc::getNaviTargetReachedDistance() const
{
  return m_naviTargetReachedDistance;
}

uint64_t BNpc::getLastNaviMoveRequest() const
{
  return m_naviLastMoveRequest;
}

bool BNpc::getNaviIsPathing() const
{
  return m_naviIsPathing;
}

void BNpc::setNaviIsPathing( bool pathing )
{
  m_naviIsPathing = pathing;
}

Common::Vector3 BNpc::getNaviLastMoveTarget() const
{
  return m_naviLastTarget;
}

Common::Vector3 BNpc::getNaviMoveTarget() const
{
  return m_naviTarget;
}

uint8_t BNpc::getEnemyType() const
{
  return m_enemyType;
}

uint64_t BNpc::getWeaponMain() const
{
  return m_weaponMain;
}

uint64_t BNpc::getWeaponSub() const
{
  return m_weaponSub;
}

const BNpcBaseData& BNpc::getSenseData() const
{
  return m_senseData;
}

uint16_t BNpc::getModelChara() const
{
  return m_modelChara;
}

uint8_t BNpc::getLevel() const
{
  return m_level;
}

void BNpc::lowerLeveLevel( uint8_t level )
{
  if( !isAlive() || !level || level >= m_level || !m_maxHp )
    return;
  const auto hp = static_cast< uint64_t >( m_hp );
  const auto maximum = m_maxHp;
  m_level = level;
  calculateStats();
  m_maxHp = Math::CalcStats::calculateMaxHp( *getAsChara() );
  m_hp = std::max< uint32_t >( 1, static_cast< uint32_t >( hp * m_maxHp / maximum ) );
}

uint32_t BNpc::getBNpcBaseId() const
{
  return m_bNpcBaseId;
}

uint32_t BNpc::getBNpcNameId() const
{
  return m_bNpcNameId;
}

void BNpc::createSubActors( const std::vector< std::string >& names )
{
  if( names.size() > Common::MAX_DISPLAYED_ACTORS - 2 )
    throw std::invalid_argument( "Too many subactors for one spawn group" );
  cancelSubActors();
  m_subActors.clear();
  for( const auto& name : names )
    m_subActors.push_back( { name, static_cast< uint8_t >( m_subActors.size() + 1 ), getPos(), getRot() } );
}

SubActor* BNpc::getSubActor( const std::string& name )
{
  for( auto& actor : m_subActors )
    if( actor.name == name )
      return &actor;
  return nullptr;
}

void BNpc::cancelSubActors()
{
  for( auto& actor : m_subActors )
    actor.interrupt();
}

bool BNpc::attachPart( const BNpc& parent )
{
  auto& exd = Common::Service< Data::ExdData >::ref();
  auto base = exd.getRow< Excel::BNpcBase >( parent.getBNpcBaseId() );
  if( !base || !base->data().Parts )
    return false;
  auto row = exd.getRow< Excel::BNpcParts >( base->data().Parts );
  if( !row )
    return false;
  const auto& parts = row->data();
  for( uint8_t slot = 0; slot < std::size( parts.Parts ); ++slot )
  {
    if( parts.Parts[ slot ] != getBNpcBaseId() )
      continue;
    m_partParentId = parent.getId();
    m_partIndex = slot;
    m_partX = parts.OffsetX[ slot ] * parent.m_baseScale;
    m_partZ = parts.OffsetZ[ slot ] * parent.m_baseScale;
    m_radius = parts.Radius[ slot ] > 0.f ? parts.Radius[ slot ] : parent.getRadius();
    setFlag( Immobile | TurningDisabled | AutoAttackDisabled );
    updatePartPosition( parent, false );
    return true;
  }
  return false;
}

void BNpc::updatePartPosition( const BNpc& parent, bool broadcastUpdate )
{
  // The client follows the animated attachment. Combat range uses the
  // horizontal offset in the parent's facing, with no bone height added.
  const auto pos = Common::Util::getOffsettedPosition( parent.getPos(), parent.getRot(), -m_partX, 0.f, m_partZ );
  if( parent.getRot() != getRot() )
    setRot( parent.getRot() );
  if( ( pos - getPos() ).lengthSq() > 0.000001f )
    setPos( pos, broadcastUpdate );
}

void BNpc::setPartState( const BNpc& part, PartState state )
{
  if( part.getPartParentId() == getId() )
    setModelPartState( part.getPartIndex(), state, state == PartState::Broken ? part.getId() : Common::INVALID_GAME_OBJECT_ID );
}

void BNpc::setModelPartState( uint8_t index, PartState state, uint32_t target )
{
  const auto value = static_cast< uint8_t >( state );
  if( index >= m_partStates.size() || m_partStates[ index ] == value )
    return;
  m_partStates[ index ] = value;
  // Supplying a target triggers the client's part destruction log and VFX.
  Network::Util::Packet::sendActorControl( getInRangePlayerIds(), getId(), SetPartState, index, value, target );
}

static bool usesEncounterVisibility( const BNpc& mob )
{
  return mob.getBNpcNameId() == 1801 ||
         ( mob.getTerritoryTypeId() == 367 && mob.getLayoutId() == 4893332 ) ||
         ( mob.getTerritoryTypeId() == 167 && mob.getLayoutId() == 3995259 ) ||
         ( mob.getTerritoryTypeId() == 160 && mob.getLayoutId() == 4378135 );
}

void BNpc::spawn( PlayerPtr pTarget )
{
  if( usesEncounterVisibility( *this ) && hasFlag( Invisible ) )
    return;
  if( !pTarget->canSpawnGroup( 1 + m_subActors.size() ) )
    return;
  m_lastRoamTargetReachedTime = Common::Util::getTimeSeconds();

  auto& server = Common::Service< World::WorldServer >::ref();
  sendNpcSpawn( *this, *pTarget, [&]( auto packet ) {
    server.queueForPlayer( pTarget->getCharacterId(), std::move( packet ) );
  } );
  for( const auto& actor : m_subActors )
    server.queueForPlayer( pTarget->getCharacterId(), std::make_shared< NpcSpawnPacket >( *this, *pTarget, &actor ) );
}

void BNpc::despawn( PlayerPtr pTarget )
{
  for( const auto& actor : m_subActors )
    if( actor.actorId )
      pTarget->freePlayerSpawnId( actor.actorId );
    else
      pTarget->freePlayerSpawnId( getId(), actor.ordinal );
  pTarget->freePlayerSpawnId( getId() );
}

BNpcState BNpc::getState() const
{
  return m_state;
}

void BNpc::setState( BNpcState state )
{
  m_state = state;
}

float BNpc::getCurrentSpeed() const
{
  if( getTerritoryTypeId() == 160 && getBNpcBaseId() == 2289 && getState() == Entity::BNpcState::Combat )
    return getWalkSpeed();
  auto state = getState();
  // The Dominion is over 350 yalms away. Allow time for the bend in the pass.
  if( state == BNpcState::Retreat && getFateId() == 505 && getBNpcNameId() == 655 && hasFlag( Untargetable ) )
    return 9.5f;
  bool isRunning = state == Entity::BNpcState::Retreat || state == Entity::BNpcState::Combat || !m_buddyOwner.expired();
  return isRunning ? getRunSpeed() : getWalkSpeed();
}

bool BNpc::moveTo( const Vector3& pos, float targetReachedDist )
{
  auto yThreshold = 2.5f;

  if( targetReachedDist == std::numeric_limits< float >::max() )
    targetReachedDist = getNaviTargetReachedDistance();

  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( getTerritoryId() );
  auto pNaviProvider = pZone ? pZone->getNaviProvider() : nullptr;

  // Without a usable agent, measure arrival from the actor. getAgentPos
  // returns the world origin for an inactive slot.
  if( !pNaviProvider || !pNaviProvider->isAgentNavigable( getAgentId() ) )
  {
    setNaviIsPathing( false );
    return Common::Util::distance2D( m_pos.x, m_pos.z, pos.x, pos.z ) <= targetReachedDist &&
           std::fabs( m_pos.y - pos.y ) <= yThreshold;
  }

  auto pos1 = pNaviProvider->getAgentPos( getAgentId() );

  auto dY = std::fabs( pos.y - pos1.y );
  auto dXZ = Common::Util::distance2D( pos1.x, pos1.z, pos.x, pos.z );
  // todo: find the real y diff retail uses to determine if we should move

  auto distance = Common::Util::distance( pos1, pos );

  if( pNaviProvider->isFalling( getAgentId() ) )
  {
    setPos( pos1 );
    return false;
  }
  if( dXZ <= targetReachedDist && dY <= yThreshold &&
      ( dY <= 0.6f || pNaviProvider->hasLineOfSight( pos1, pos, true ) ) )
  {
    // Reached destination
    face( pos );
    setPos( pos1 );

    auto ignoreAgentCollision = false;
    auto ignoreObstacles = false;
    if( m_pController )
    {
      const auto& flags = m_pController->getPath().m_flags;
      ignoreAgentCollision = ( flags & AI::Controller::Controller::PathFlags::IgnoreActorCollision );
      ignoreObstacles = ( flags & AI::Controller::Controller::PathFlags::IgnoreObstacles );
    }

    auto newAgentId = pNaviProvider->updateAgentPosition( getAgentId(), pos1, getRadius(), getCurrentSpeed(), ignoreAgentCollision, ignoreObstacles );
    setAgentId( newAgentId );
    m_naviTarget = pos;
    m_naviLastTarget = pos;
    m_naviIsPathing = false;
    return true;
  }

  m_naviLastTarget = pos;
  m_naviTarget = pos;
  m_naviIsPathing = true;
  pZone->updateActorPosition( *this );
  face( pos );
  if( distance > 2.0f )
    face( { ( pos.x - pos1.x ) + pos.x, 1.0f, ( pos.z - pos1.z ) + pos.z } );
  else
    face( pos );
  setPos( pos1 );
  return false;
}

bool BNpc::moveTo( const Chara& targetChara, float targetReachedDist )
{
  return moveTo( targetChara.getPos(), targetReachedDist );
}

float mapSpeedToRange( float speed, float minSpeed = 0.0f, float maxSpeed = 18.0f )
{
  // Clamp the speed to valid range
  speed = std::max( minSpeed, std::min( maxSpeed, speed ) );

  // Map from [minSpeed, maxSpeed] to [-π, π]
  float normalized = ( speed - minSpeed ) / ( maxSpeed - minSpeed );// [0, 1]
  return ( normalized * 2.0f - 1.0f ) * 3.1415927f;                 // [-π, π]
}


bool BNpc::isFacingLocked() const
{
  if( m_facingLockedUntil > Common::Util::getTimeMs() )
    return true;
  auto cast = getCurrentAction();
  return cast && !cast->isInterrupted() && cast->getActionData() &&
         World::Action::isDirectional( static_cast< Common::CastType >( cast->getActionData()->data().EffectType ) );
}

void BNpc::finishDirectionalCast( uint32_t actionId )
{
  // The result packet advertises a 0.6 s animation lock. Some hits land later.
  const auto duration = std::max( 600u, World::Action::integrityDelayMs( true, actionId ) );
  m_facingLockedUntil = Common::Util::getTimeMs() + duration;
}

void BNpc::warpTo( const Common::Vector3& destination )
{
  setPos( destination );
  server().queueForPlayers( getInRangePlayerIds(), makeWarp( getId(), WARP_TYPE_NON, getPos(), getRot() ) );
  m_lastPos = m_pos;
  m_lastRot = m_rot;
}

void BNpc::sendPositionUpdate( uint64_t tickCount )
{
  if( usesEncounterVisibility( *this ) && hasFlag( Invisible ) )
    return;
  if( ( tickCount - m_lastPosUpdate ) <= 333 )
    return;

  // The first position update has no previous sample; treat it as a stop.
  const uint64_t previousPosUpdate = m_lastPosUpdate;
  m_lastPosUpdate = tickCount;
  const uint64_t elapsedMs = previousPosUpdate && tickCount > previousPosUpdate ?
                            tickCount - previousPosUpdate : 0;
  const bool magitekRider = isCastrumMagitekRider( *this );

  uint8_t animationType = 2;

  if( m_state == BNpcState::Combat || m_state == BNpcState::Retreat || !m_buddyOwner.expired() )
    animationType = 0;

  if( m_lastPos.x != m_pos.x || m_lastPos.y != m_pos.y || m_lastPos.z != m_pos.z || m_lastRot != m_rot )
  {
    auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
    auto pZone = teriMgr.getTerritoryByGuId( getTerritoryId() );

    if( !pZone )
    {
      Logger::error( "BNpc::sendPositionUpdate: No zone for id: {}", getTerritoryId() );
      return;
    }

    uint16_t animationSpeed = 0;
    if( magitekRider )
    {
      // Mounted magitek riders use actual displacement over the elapsed tick,
      // in tenths of a yalm per second, instead of encoding speed as a rotation.
      const auto displacement = Common::Util::distance( m_lastPos, m_pos );
      if( displacement > 0.0001f && elapsedMs > 0 )
      {
        const double velocity = static_cast< double >( displacement ) * 10000.0 /
                                static_cast< double >( elapsedMs );
        animationType = velocity > static_cast< double >( Common::MoveSpeed::Walk ) ?
                        static_cast< uint8_t >( Common::MoveType::Running ) :
                        static_cast< uint8_t >( Common::MoveType::Walking );
        animationSpeed = static_cast< uint16_t >( std::min( 255.0, velocity + 0.5 ) );
      }
      // First update, idle and turning carry no travel speed.
    }
    else
    {
      // not 100% certain of this range, but with limited samples i tested, it looked somewhat correct
      float s1 = mapSpeedToRange( getCurrentSpeed(), 0, 25.5f );
      animationSpeed = Common::Util::floatToUInt8Rot( s1 );
    }

    const auto nav = pZone->getNaviProvider();
    const auto state = nav && nav->isFalling( getAgentId() ) ? Common::MoveState::StartFalling : Common::MoveState::No;
    auto movePacket = std::make_shared< MoveActorPacket >( *this, 0x3A, animationType, state, animationSpeed );
    server().queueForPlayers( getInRangePlayerIds(), movePacket );
  }
  m_lastPos = m_pos;
  m_lastRot = m_rot;
}

const Sapphire::Entity::HateList& BNpc::getHateList() const
{
  return m_hateList;
}

void BNpc::hateListClear()
{
  m_mugged = false;
  m_facingLockedUntil = 0;
  m_stunResistanceUntil = 0;
  m_stunCount = 0;
  Network::Util::Packet::sendActorControl( getInRangePlayerIds(), getId(), ToggleWeapon, 0, 1, 1 );
  Network::Util::Packet::sendActorControl( getInRangePlayerIds(), getId(), SetBattle );

  for( const auto& hatePair : m_hateList )
  {
    const auto& listEntry = hatePair.second;

    // A player can leave visual range before the monster resets.
    if( listEntry->m_pChara->isPlayer() )
      notifyPlayerDeaggro( listEntry->m_pChara );
  }
  m_hateList.clear();
  if( m_pOwner )
    setOwner( nullptr );
}

uint32_t BNpc::hateListGetValue( const Sapphire::Entity::CharaPtr& pChara )
{
  auto pos = m_hateList.find( pChara->getId() );
  if( pos != m_hateList.end() )
    return pos->second->m_hateAmount;

  return 0;
}

uint32_t BNpc::hateListGetHighestValue()
{
  uint32_t maxHate = 0;
  HateListEntryPtr entry;
  for( const auto& hatePair : m_hateList )
  {
    const auto& listEntry = hatePair.second;
    if( listEntry->m_hateAmount > maxHate )
    {
      maxHate = listEntry->m_hateAmount;
      entry = listEntry;
    }
  }

  if( entry && maxHate != 0 )
    return entry->m_hateAmount;

  return 0;
}

CharaPtr BNpc::hateListGetHighest()
{
  // Equal enmity does not dislodge the current target. Use actor ID as the
  // deterministic fallback when there is no incumbent among the leaders.
  HateListEntryPtr leader;
  const auto current = getTargetId();
  for( const auto& [ id, entry ] : m_hateList )
  {
    if( !entry->m_hateAmount )
      continue;
    if( !leader || entry->m_hateAmount > leader->m_hateAmount ||
        ( entry->m_hateAmount == leader->m_hateAmount &&
          ( id == current || ( leader->m_pChara->getId() != current && id < leader->m_pChara->getId() ) ) ) )
      leader = entry;
  }
  return leader ? leader->m_pChara : nullptr;
}

void BNpc::hateListAdd( const CharaPtr& pChara, int32_t hateAmount )
{
  if( !isAlive() || !pChara || !canInteractWithFate( *pChara ) )
    return;

  if( hateAmount > 0 )
  {
    auto pos = m_hateList.find( pChara->getId() );
    if( pos != m_hateList.end() )
    {
      hateListUpdate( pChara, hateAmount );
      return;
    }

    // Linked enemies acquire the puller without starting another link search.
    const auto pPlayer = pChara->getAsPlayer();
    auto addEntry = [&]( BNpc& enemy, int32_t amount )
    {
      auto entry = std::make_shared< HateListEntry >();
      entry->m_hateAmount = amount;
      entry->m_pChara = pChara;
      enemy.m_hateList.emplace( pChara->getId(), entry );
      if( pPlayer )
      {
        pPlayer->onMobAggro( enemy );
        World::Manager::PlayerMgr::sendDebug( *pPlayer, "New Aggro: {}, Aggro gained: {}", amount, amount );
      }
    };

    if( !m_hateList.empty() || !m_pInfo || !m_pInfo->LinkGroup || !m_pInfo->LinkRange ||
        !getEnemyType() || hasFlag( Untargetable | Invisible | PassiveObject ) )
    {
      addEntry( *this, hateAmount );
      return;
    }

    std::vector< std::pair< float, BNpcPtr > > links;
    for( const auto& other : m_inRangeBNpc )
    {
      if( !other || other.get() == this || !other->m_pInfo || other->m_pInfo->LinkGroup != m_pInfo->LinkGroup ||
          other->getTerritoryId() != getTerritoryId() || other->getBoundEncounterId() != getBoundEncounterId() ||
          other->getFateId() != getFateId() || !other->getEnemyType() || !other->isAlive() ||
          ( other->getState() != BNpcState::Idle && other->getState() != BNpcState::Roaming ) ||
          !other->m_hateList.empty() || other->hasFlag( Untargetable | Invisible | PassiveObject ) ||
          other->getPermissionInvisibility() || !other->canInteractWithFate( *pChara ) )
        continue;
      const auto distance = Common::Util::distance( getPos(), other->getPos() );
      if( distance <= m_pInfo->LinkRange )
        links.emplace_back( distance, other );
    }
    std::sort( links.begin(), links.end(), []( const auto& a, const auto& b ) {
      return a.first == b.first ? a.second->getId() < b.second->getId() : a.first < b.first;
    } );
    if( m_pInfo->LinkCountLimit && links.size() > m_pInfo->LinkCountLimit )
      links.resize( m_pInfo->LinkCountLimit );

    if( pPlayer && !links.empty() )
    {
      std::vector< uint32_t > helpers;
      helpers.reserve( links.size() );
      for( const auto& link : links )
      {
        helpers.push_back( link.second->getId() );
      }
      pPlayer->sendCallForHelp( getId(), helpers );
      if( const auto party = pPlayer->getPartyId() )
      {
        for( const auto& member : m_inRangePlayers )
        {
          if( member != pPlayer && member->getPartyId() == party )
          {
            member->sendCallForHelp( getId(), helpers );
          }
        }
      }
    }

    addEntry( *this, hateAmount );
    for( const auto& [ distance, other ] : links )
    {
      addEntry( *other, 1 );
      other->aggro( pChara );
      other->hateListUpdatePlayers();
    }
  }
}

void BNpc::hateListAddDelayed( const CharaPtr& pChara, int32_t hateAmount )
{
  if( !isAlive() || !pChara || !canInteractWithFate( *pChara ) )
    return;

  auto& taskMgr = Common::Service< World::Manager::TaskMgr >::ref();
  auto delayedEmnityTask = std::make_shared< World::DelayedEmnityTask >( 5000, getAsBNpc(), pChara, hateAmount );
  taskMgr.queueTask( delayedEmnityTask );
}

void BNpc::hateListUpdate( const CharaPtr& pChara, int32_t hateAmount )
{
  if( !isAlive() || !pChara || !canInteractWithFate( *pChara ) )
    return;

  auto pos = m_hateList.find( pChara->getId() );
  if( pos != m_hateList.end() )
  {
    auto& listEntry = pos->second;
    auto currentHate = listEntry->m_hateAmount;
    listEntry->m_hateAmount = static_cast< uint32_t >( std::clamp< int64_t >(
      static_cast< int64_t >( currentHate ) + hateAmount, 0, UINT32_MAX ) );

    if( auto player = pChara->getAsPlayer() )
    {
      player->hateListLetterUpdate( *this );
      World::Manager::PlayerMgr::sendDebug( *player, "New Aggro: {}, Aggro gained: {}", listEntry->m_hateAmount,
                                            hateAmount );
    }
  }
  else
  {
    hateListAdd( pChara, hateAmount );
  }

  hateListUpdatePlayers();
}

void BNpc::hateListRemove( const CharaPtr& pChara )
{
  auto pos = m_hateList.find( pChara->getId() );
  if( pos == m_hateList.end() )
    return;

  m_hateList.erase( pos );
  if( m_pOwner == pChara )
    setOwner( hateListGetHighest() );

  if( pChara->isPlayer() )
  {
    PlayerPtr tmpPlayer = pChara->getAsPlayer();
    tmpPlayer->onMobDeaggro( *this );
  }
}

uint32_t BNpc::getTriggerOwnerId() const
{
  return m_triggerOwnerId;
}

void BNpc::setTriggerOwnerId( uint32_t triggerOwnerId )
{
  m_triggerOwnerId = triggerOwnerId;
}

bool BNpc::hateListHasActor( const Sapphire::Entity::CharaPtr& pChara )
{
  return m_hateList.find( pChara->getId() ) != m_hateList.end();
}

std::vector< CharaPtr > BNpc::getHateList()
{
  std::vector< CharaPtr > hateList = {};

  for( const auto& hatePair : m_hateList )
  {
    const auto& entry = hatePair.second;
    hateList.push_back( entry->m_pChara );
  }

  return hateList;
}

void BNpc::hateListUpdatePlayers()
{
  for( const auto& hatePair : m_hateList )
  {
    const auto& listEntry = hatePair.second;
    // update entire hatelist for all players who are on aggro with this bnpc
    if( listEntry->m_pChara->isPlayer() )
    {
      auto pPlayer = listEntry->m_pChara->getAsPlayer();
      Network::Util::Packet::sendHateList( *pPlayer );
    }
  }
}

void BNpc::aggro( const Sapphire::Entity::CharaPtr& pChara )
{
  if( !isAlive() || !pChara || !canInteractWithFate( *pChara ) )
    return;

  // Damage can still establish ownership and kill credit without selecting
  // a target, entering battle stance or starting a combat timeline.
  if( hasFlag( PassiveObject ) )
    return;

  if( !hateListHasActor( pChara ) )
  {
    // Seeing an offline player should cost the tank one hit to overcome, as for linked pulls.
    hateListAdd( pChara, Common::isOfflineSession() && pChara->isPlayer() ? 1 : 1000 );
    hateListUpdatePlayers();
    if( m_pOwner == pChara )
    {
      setOwner( hateListGetHighest() );
    }
  }

  const auto leader = hateListGetHighest();
  if( !leader )
    return;

  // A transfer (including Provoke) must not restart the rotation or the
  // opening swing timer. Only enter battle once per pull.
  if( m_state != BNpcState::Combat )
  {
    if( m_pGambitPack && m_pGambitPack->getAsTimeLine() )
      m_pGambitPack->getAsTimeLine()->start();
    auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
    m_lastAttack = Common::Util::getTimeMs() + static_cast< uint32_t >( rng.getRandGenerator< float >( 500, 1000 ).next() );
    setStance( Stance::Active );
    m_state = BNpcState::Combat;
    Network::Util::Packet::sendActorControl( getInRangePlayerIds(), getId(), SetBattle, 1 );
    sendQuestClaim();
  }
  if( getTargetId() != leader->getId() )
    changeTarget( leader->getId() );
}

void BNpc::deaggro( const CharaPtr& pChara )
{
  // notifyPlayerDeaggro below owns the player notification for this path.
  if( m_hateList.erase( pChara->getId() ) )
  {
    if( getTargetId() == pChara->getId() )
      updateAggroTarget();
    hateListUpdatePlayers();
    if( m_pOwner == pChara )
    {
      setOwner( hateListGetHighest() );
    }
  }

  if( pChara->isPlayer() )
    notifyPlayerDeaggro( pChara );
}

void BNpc::notifyPlayerDeaggro( const CharaPtr& pChara )
{
  if( m_hateList.empty() )
  {
    Network::Util::Packet::sendActorControl( getInRangePlayerIds(), getId(), ToggleWeapon, 0, 1, 1 );
    Network::Util::Packet::sendActorControl( getInRangePlayerIds(), getId(), SetBattle );
  }

  PlayerPtr tmpPlayer = pChara->getAsPlayer();
  tmpPlayer->onMobDeaggro( *this );

  if( getTriggerOwnerId() == pChara->getId() )
    server().playerEvents().npcTriggerOwnerDeaggro.publish( { *tmpPlayer, *this } );
}

void BNpc::onTick()
{
  Chara::onTick();

  // A scripted healer can be under attack without having its own hate list.
  if( isAlive() && getMp() < getMaxMp() && !hasModifier( ParamModifier::MpRestRegenSuppressed ) )
    restoreMP( getMaxMp() / 50 + 1 );

  // A scripted departure after victory is not a combat reset.
  if( m_state == BNpcState::Retreat && !( getFateId() == 505 && getBNpcNameId() == 655 && hasFlag( Untargetable ) ) )
    restHp();
}

void BNpc::update( uint64_t tickCount )
{
  if( auto cast = getCurrentAction(); cast && hasStatusEffectByFlag( StatusEffectFlag::LockActions ) )
    cast->setInterrupted( Common::ActionInterruptType::RegularInterrupt );
  Chara::update( tickCount );
  for( auto& actor : m_subActors )
    actor.update();

  if( isDungeonHazard() )
    m_hazard.update( *this, tickCount );
  else if( m_pController && !hasFlag( PassiveObject ) )
    m_pController->update( tickCount );
  // removed check for now, replaced by position check to last position
  //if( m_dirtyFlag & DirtyFlag::Position )
  sendPositionUpdate( tickCount );
}

void BNpc::restHp()
{
  // Behemoth has already lost half its health by the time it reaches the Dominion.
  const auto cap = getFateId() == 506 && getBNpcNameId() == 655 ? getMaxHp() / 2 : getMaxHp();
  if( m_hp < cap )
    m_hp = std::min( cap, m_hp + static_cast< uint32_t >( getMaxHp() * 0.1f + 1 ) );

  Network::Util::Packet::sendHudParam( *this );
}

void BNpc::onActionHostile( CharaPtr pSource, int32_t aggro )
{
  // The passing Eye can take damage in Crystal Light without keeping
  // the party in combat or becoming a target for companion assists.
  if( getLayoutId() == 4000401 )
    return;
  if( !isAlive() || ( isDungeonHazard() && hasFlag( Untargetable ) ) )
    return;

  if( !OfflineParty::canResolveAction( *pSource, *this ) )
    return;

  if( auto pet = pSource->getAsBNpc(); pet && SummonedPet::identify( *pet ) )
  {
    auto owner = pet->getBuddyOwner();
    if( !owner || !owner->canResolveAction( *this ) || !owner->isHostile( *this ) )
      return;
    if( !hateListHasActor( owner ) )
      hateListUpdate( owner, 1 );
    if( !m_pOwner ) setOwner( owner );
  }
  // Shadewalker transfers only newly earned hate. Update both entries
  // before choosing a target, without recursively transferring it again.
  if( auto ninja = pSource->getAsPlayer(); ninja && aggro > 0 && ninja->hasStatusEffect( 788 ) && ninja->getPartyId() )
  {
    for( const auto& actor : ninja->getActionTargets( false ) )
    {
      auto member = actor->getAsPlayer();
      if( !member || !member->isAlive() || member == ninja || member->getPartyId() != ninja->getPartyId() ||
          member->getTerritoryId() != getTerritoryId() || !member->canResolveAction( *this ) ) continue;
      auto silhouette = member->getStatusEffectById( 787 );
      if( !silhouette || silhouette->getSrcActorId() != ninja->getId() ) continue;
      const auto transfer = static_cast< int32_t >( aggro * 4LL / 5 );
      if( transfer ) hateListUpdate( member, transfer );
      aggro -= transfer;
      break;
    }
  }
  hateListUpdate( pSource, aggro );

  if( getCanSwapTarget() )// todo: only call on global server tick
    updateAggroTarget();

  if( !m_pOwner )
    setOwner( pSource );
}

void BNpc::onDeath()
{
  m_facingLockedUntil = 0;
  if( SummonedPet::identify( *this ) )
  {
    setTargetId( INVALID_GAME_OBJECT_ID64 );
    m_state = BNpcState::Dead;
    hateListClear();
    return; // The owner's next update dismisses the pet.
  }
  if( getFateId() )
  {
    auto pZone = Common::Service< World::Manager::TerritoryMgr >::ref().getTerritoryByGuId( getTerritoryId() );
    if( pZone && pZone->getFateMgr() )
      pZone->getFateMgr()->onDeath( *this );
  }
  cancelSubActors();
  auto& playerMgr = Common::Service< World::Manager::PlayerMgr >::ref();
  auto& taskMgr = Common::Service< World::Manager::TaskMgr >::ref();
  auto& lootTableMgr = Common::Service< World::Manager::LootTableMgr >::ref();
  auto& inventoryMgr = Common::Service< World::Manager::InventoryMgr >::ref();

  setTargetId( INVALID_GAME_OBJECT_ID64 );
  m_currentStance = Stance::Passive;
  m_state = BNpcState::Dead;
  m_timeOfDeath = Common::Util::getTimeSeconds();
  setOwner( nullptr );

  taskMgr.queueTask( World::makeFadeBNpcTask( 10000, getAsBNpc() ) );
  taskMgr.queueTask( World::makeRemoveBNpcTask( 12000, getAsBNpc() ) );

  if( auto pZone = Common::Service< World::Manager::TerritoryMgr >::ref().getTerritoryByGuId( getTerritoryId() );
      pZone && Common::isOfflineSession() && pZone->getTerritoryTypeId() == 561 &&
      ( getLayoutId() == World::Palace::MimicLayout ||
        ( getLayoutId() >= World::Palace::FirstLureLayout &&
          getLayoutId() < World::Palace::FirstLureLayout + World::Palace::LureCount ) ||
        ( getLayoutId() >= World::Palace::FirstGuardLayout &&
          getLayoutId() < World::Palace::FirstGuardLayout + World::Palace::GuardCount ) ) )
  {
    hateListClear();
    return;
  }

  const auto baseExp = monsterBaseExp( *this );

  // A companion can defeat a private leve target before its owner joins the hate list.
  // Only award the objective. Normal kill rewards still require player participation.
  if( getTriggerOwnerId() && !m_hateList.count( getTriggerOwnerId() ) )
  {
    auto zone = Common::Service< World::Manager::TerritoryMgr >::ref().getTerritoryByGuId( getTerritoryId() );
    auto owner = zone ? zone->getPlayer( getTriggerOwnerId() ) : nullptr;
    if( owner && owner->isAlive() && owner->getPartyId() )
      for( const auto& [ id, entry ] : m_hateList )
      {
        if( !OfflineParty::isCompanion( id ) )
          continue;
        auto member = entry->m_pChara->getAsPlayer();
        if( member && member->getPartyId() == owner->getPartyId() )
        {
          BattleLeve::credit( *owner, *this );
          break;
        }
      }
  }

  for( const auto& hatePair : m_hateList )
  {
    const auto& pHateEntry = hatePair.second;
    auto pPlayer = pHateEntry->m_pChara->getAsPlayer();
    if( pPlayer && LivingWorld::isVisitor( pPlayer->getId() ) )
    {
      LivingWorld::credit( *pPlayer, *this );
      continue;
    }

    // Companions follow their owner's level and never receive individual kill rewards.
    if( pPlayer && pPlayer->getCharacterId() && !OfflineParty::isCompanion( pPlayer->getId() ) )
    {
      if( auto pTable = lootTableMgr.getMonsterLoot( getBNpcNameId() ) )
        taskMgr.queueTask( makeLootBNpcTask( *pPlayer, pTable->lootTable, 2000, m_mugged ) );

      playerMgr.sendDebug( *pPlayer, ( "Killed Layout ID: " + std::to_string( getLayoutId() ) ) );

      server().playerEvents().npcKillCredited.publish( { *pPlayer, *this } );
      const auto& rules = OfflineRules::get();
      playerMgr.onMonsterKill( *pPlayer, *this, baseExp );
      if( rules.monsterGil )
        pPlayer->addCurrency( CurrencyType::Gil, rules.monsterGil );
    }
  }

  hateListClear();
}

uint32_t BNpc::getTimeOfDeath() const
{
  return m_timeOfDeath;
}

void BNpc::setTimeOfDeath( uint32_t timeOfDeath )
{
  m_timeOfDeath = timeOfDeath;
}

void BNpc::checkAggro()
{
  if( !isAlive() || m_state == BNpcState::Retreat || hasFlag( Untargetable | PassiveObject ) )
    return;

  // passive mobs should ignore players unless aggro'd
  if( m_aggressionMode == 1 )
    return;

  if( !getHateList().empty() )
  {
    return;
  }

  bool hasAggro = false;
  auto pCharaSelf = getAsChara();
  static auto pBattalionFilter = std::make_shared< World::AI::OwnBattalionFilter >();

  auto& teriMgr = Common::Service< Manager::TerritoryMgr >::ref();

  auto pTeri = teriMgr.getTerritoryByGuId( getTerritoryId() );

  if( !pTeri )
    return;

  auto pNavi = pTeri->getNaviProvider();

  // Do not pull the idle boss by proximity while its introduction is
  // playing. This leaves other enemies and explicit attacks alone.
  const auto instance = pTeri->getAsInstanceContent();
  if( instance )
    if( auto dungeon = instance->getActiveDungeon(); dungeon && dungeon->watchingBossIntro( *this ) )
      return;
  const bool isInstance = instance != nullptr;
  auto calculateAdjustedRange = [ this, isInstance ]( float baseRange, const CharaPtr& target ) -> float {
    if( isInstance || target->getEffectiveLevel() <= getLevel() )
      return baseRange;

    auto levelDiff = target->getEffectiveLevel() - getLevel();
    if( levelDiff >= 10 )
      return 0.0f;

    return std::max< float >( 0.0f, baseRange - std::pow( 1.53f, static_cast< float >( levelDiff ) * 0.6f ) );
  };

  auto canSenseTarget = [ this, &pNavi ]( const CharaPtr& target ) {
    if( target->isPlayer() && target->hasStatusEffect( 614 ) && !getRank() &&
        getLevel() < target->getEffectiveLevel() + 10 )
      return false;
    if( pNavi && !pNavi->visible( getPos(), target->getPos(), target->getId() ) )
      return false;
    return Common::Util::distance( getPos(), target->getPos() ) <= getCombatRange() + target->getRadius() ||
           ( pNavi && !hasFlag( Immobile ) && pNavi->isPointReachable( getPos(), target->getPos() ) );
  };

  for( uint32_t i = 0; i < 2; ++i )
  {
    float senseRange = m_senseData.SenseRange[ i ];

    switch( m_senseData.Sense[ i ] )
    {
      case SenseType::HEARING:
      {
        auto actors = getInRangeActors();
        for( const auto& actor : actors )
        {
          if( !actor->isChara() )
            continue;

          auto pCharaTarget = actor->getAsChara();

          if( !pCharaTarget->isAlive() )
            continue;

          // if this chara is in our battalion, dont aggro
          if( !canInteractWithFate( *pCharaTarget ) || pBattalionFilter->isApplicable( pCharaSelf, pCharaTarget ) )
            continue;

          if( auto pBNpc = pCharaTarget->getAsBNpc() )
            if( pBNpc->hateListGetHighest() == nullptr &&
                pBNpc->getAggressionMode() == 1 )
              continue;


          if( auto pPlayer = actor->getAsPlayer() )
            if( !pPlayer->isRunning() )
              continue;

          // diminish sense range if required.
          float adjustedSenseRange = calculateAdjustedRange( senseRange, pCharaTarget );
          float distance = Common::Util::distance( getPos(), actor->getPos() );
          if( distance < adjustedSenseRange )
          {
            if( !canSenseTarget( pCharaTarget ) )
              continue;

            aggro( pCharaTarget );
            hasAggro = true;
            break;
          }
        }
        break;
      }

      case SenseType::VISION:
      {
        auto actors = getInRangeActors();
        for( const auto& actor : actors )
        {
          if( !actor->isChara() )
            continue;

          auto pCharaTarget = actor->getAsChara();

          // if this chara is in our battalion, dont aggro
          if( !canInteractWithFate( *pCharaTarget ) || pBattalionFilter->isApplicable( pCharaSelf, pCharaTarget ) )
            continue;


          if( auto pBNpc = pCharaTarget->getAsBNpc() )
            if( pBNpc->hateListGetHighest() == nullptr &&
                pBNpc->getAggressionMode() == 1 )
              continue;

          if( !pCharaTarget->isAlive() )
            continue;

          // Check if player is within sense range first (distance check)
          float distance = Common::Util::distance( getPos(), actor->getPos() );

          // Diminish sense range if required
          float adjustedSenseRange = calculateAdjustedRange( senseRange, pCharaTarget );

          if( distance > adjustedSenseRange )
            continue;// Too far away

          // Vision cone check
          // Calculate vector from BNPC to player
          const auto& bnpcPos = getPos();
          const auto& playerPos = actor->getPos();

          float deltaX = playerPos.x - bnpcPos.x;
          float deltaZ = playerPos.z - bnpcPos.z;

          // Calculate angle from BNPC to player
          float angleToPlayer = atan2( deltaX, deltaZ );

          // Get BNPC's facing direction (rotation)
          float bnpcRotation = getRot();

          // Calculate the difference between BNPC rotation and angle to player
          float angleDiff = angleToPlayer - bnpcRotation;

          // Normalize angle difference to [-PI, PI]
          while( angleDiff > PI ) angleDiff -= 2.0f * PI;
          while( angleDiff < -PI ) angleDiff += 2.0f * PI;

          // Check if player is within the 75-degree vision cone (37.5 degrees on each side)
          float halfConeAngle = ( 75.0f * PI / 180.0f ) / 2.0f;

          if( std::abs( angleDiff ) <= halfConeAngle )
          {
            if( !canSenseTarget( pCharaTarget ) )
              continue;

            aggro( pCharaTarget );
            hasAggro = true;
            break;
          }
        }
        break;
      }


      case SenseType::PRESENCE:
      {
        auto actors = getInRangeActors();
        for( const auto& actor : actors )
        {
          if( !actor->isChara() )
            continue;

          auto pCharaTarget = actor->getAsChara();

          // if this chara is in our battalion, dont aggro
          if( !canInteractWithFate( *pCharaTarget ) || pBattalionFilter->isApplicable( pCharaSelf, pCharaTarget ) )
            continue;

          if( auto pBNpc = pCharaTarget->getAsBNpc() )
            if( pBNpc->hateListGetHighest() == nullptr &&
                pBNpc->getAggressionMode() == 1 )
              continue;

          if( !pCharaTarget->isAlive() )
            continue;

          float distance = Common::Util::distance( getPos(), actor->getPos() );
          if( distance < senseRange )
          {
            if( !canSenseTarget( pCharaTarget ) )
              continue;

            aggro( pCharaTarget );
            hasAggro = true;
            break;
          }
        }

        break;
      }

      default:
        break;
    }
    if( hasAggro )
      break;
  }
  /*
    //legacy code
    if( pClosestChara && pClosestChara->isAlive() && ( getEnemyType() != 0 && pClosestChara->isPlayer() ) )
    {
      // will use this range if chara level is lower than bnpc, otherwise diminishing equation applies
      float range = 14.f;

      if( pClosestChara->getLevel() > m_level )
      {
        auto levelDiff = std::abs( pClosestChara->getLevel() - this->getLevel() );

        if( levelDiff >= 10 )
          range = 0.f;
        else
          range = std::max< float >( 0.f, range - std::pow( 1.53f, static_cast< float >( levelDiff ) * 0.6f ) );
      }

      auto distance = Common::Util::distance( getPos(), pClosestChara->getPos() );

      if( distance < range )
      {
        aggro( pClosestChara );
      }
    }
    else if( pClosestChara && pClosestChara->isAlive() && ( getEnemyType() == 0 && pClosestChara->isBattleNpc() ) )
    {
      if( getBNpcType() == Common::BNpcType::Friendly )
      {
        if( pClosestChara->getAsBNpc()->getBNpcType() == Common::BNpcType::Friendly )
          return;
      }

      if( getEnemyType() == 0 && pClosestChara->getAsBNpc()->getEnemyType() == 0 )
        return;

      // will use this range if chara level is lower than bnpc, otherwise diminishing equation applies
      float range = 14.f;

      if( pClosestChara->getLevel() > m_level )
      {
        auto levelDiff = std::abs( pClosestChara->getLevel() - this->getLevel() );

        if( levelDiff >= 10 )
          range = 0.f;
        else
          range = std::max< float >( 0.f, range - std::pow( 1.53f, static_cast< float >( levelDiff ) * 0.6f ) );
      }

      auto distance = Common::Util::distance( getPos(), pClosestChara->getPos() );

      if( distance < range )
      {
        aggro( pClosestChara );
      }
    }*/
}

void BNpc::setOwner( const CharaPtr& pChara )
{
  m_pOwner = pChara;
  m_firstAttack = {};
  if( pChara )
  {
    // The client compares type 1 with the local entity and type 2 with the party ID.
    auto pPlayer = pChara->getAsPlayer();
    if( pPlayer && pPlayer->getPartyId() )
      m_firstAttack = { 2, pPlayer->getPartyId() };
    else
      m_firstAttack = { 1, pChara->getId() };
  }

  server().queueForPlayers( getInRangePlayerIds(), makeClaimPacket( *this ) );
}

void BNpc::setQuestOwner( Player& player )
{
  m_triggerOwnerId = player.getId();
  m_questOwner = player.getAsPlayer();
  // getFirstAttack already supplies the personal claim. Leave combat
  // ownership open so the first real hit sends the usual claim update,
  // even when a companion lands it after the ambush has entered combat.
  sendQuestClaim();
}

bool BNpc::isQuestEnemy() const
{
  auto player = m_questOwner.lock();
  return player && m_triggerOwnerId == player->getId();
}

BNpc::FirstAttack BNpc::getFirstAttack() const
{
  // Enmity can change independently of the player's personal quest spawn.
  // Read the current party here so Create and FirstAttack agree after regrouping.
  if( auto player = m_questOwner.lock(); player && isAlive() && m_triggerOwnerId == player->getId() )
    return player->getPartyId() ? FirstAttack{ 2, player->getPartyId() } : FirstAttack{ 1, player->getId() };
  return m_firstAttack;
}

void BNpc::sendQuestClaim()
{
  if( isAlive() && isQuestEnemy() )
    server().queueForPlayers( getInRangePlayerIds(), makeClaimPacket( *this ) );
}

void BNpc::setLevelId( uint32_t levelId )
{
  m_levelId = levelId;
}

uint32_t BNpc::getLevelId() const
{
  return m_levelId;
}

uint32_t BNpc::getFlags() const
{
  return m_flags;
}

bool BNpc::hasFlag( uint32_t flag ) const
{
  return m_flags & flag;
}

void BNpc::resetFlags( uint32_t flags )
{
  if( flags & PassiveObject )
    flags |= Immobile | NoRoam | TurningDisabled | AutoAttackDisabled;

  const auto changed = m_flags ^ flags;
  m_flags = flags;
  // Remove the broken Adjudicator until it reforms after the crawler wave.
  if( ( changed & Invisible ) && hasFlag( Invisible ) &&
      ( ( getTerritoryTypeId() == 160 && getLayoutId() == 4378135 ) ||
        ( getTerritoryTypeId() == 367 && getLayoutId() == 4893332 ) ) )
    for( const auto& viewer : m_inRangePlayers )
      if( viewer->hasSpawnedActor( getId() ) )
        despawn( viewer );

  // Publish Psycheflayer after Void Call. For Titan only viewers who
  // arrived mid-flight are missing the actor at landing.
  if( ( changed & Invisible ) && !hasFlag( Invisible ) &&
      usesEncounterVisibility( *this ) )
  {
    for( const auto& viewer : m_inRangePlayers )
      if( !viewer->hasSpawnedActor( getId() ) )
        spawn( viewer );
  }
  if( changed & BNpcFlag::Untargetable )
  {
    toggleNameHidden( hasFlag( BNpcFlag::Untargetable ) );
    if( getBNpcNameId() == 1801 && !hasFlag( Untargetable ) && !m_hateList.empty() )
    {
      Network::Util::Packet::sendActorControl( getInRangePlayerIds(), getId(), SetBattle, 1 );
      if( getFirstAttack().type )
        server().queueForPlayers( getInRangePlayerIds(), makeClaimPacket( *this ) );
      hateListUpdatePlayers();
    }
  }

  if( !( changed & BNpcFlag::Immobile ) )
    return;

  // pushActor handles initial placement. Only change agents for a live territory member.
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( getTerritoryId() );
  if( !pZone || pZone->getActiveBNpcByEntityId( getId() ).get() != this )
    return;
  auto pNavi = pZone->getNaviProvider();
  if( !pNavi )
    return;

  if( hasFlag( BNpcFlag::Immobile ) )
  {
    if( getAgentId() != -1 )
      pNavi->removeAgent( getAgentId() );
    setAgentId( -1 );
    setNaviIsPathing( false );
    setPathingActive( false );
  }
  else if( getAgentId() == -1 )
  {
    setAgentId( pNavi->addAgent( getPos(), getRadius(), getCurrentSpeed() ) );
    setPathingActive( getAgentId() != -1 );
  }
}

void BNpc::setFlag( uint32_t flag )
{
  resetFlags( m_flags | flag );
}

void BNpc::removeFlag( uint32_t flag )
{
  resetFlags( m_flags & ~flag );
}

void BNpc::clearFlags()
{
  resetFlags( 0 );
}

void BNpc::setCombatProfile( uint32_t autoAttackId, float range, uint32_t intervalMs )
{
  m_autoAttackId = autoAttackId;
  m_autoAttackIntervalMs = intervalMs;
  m_combatRange = range;
}

void BNpc::autoAttack( CharaPtr pTarget )
{
  // Aggro can schedule the opening attack in the future. Subtracting that
  // timestamp from an unsigned clock would make the first swing immediate.
  const auto now = Common::Util::getTimeMs();
  if( !m_autoAttackId || hasFlag( AutoAttackDisabled ) || !pTarget || !pTarget->isAlive() )
    return;
  const auto haste = std::clamp( getModifier( Common::ParamModifier::AttackSpeed ), 0.f, 50.f );
  const auto interval = static_cast< uint32_t >( m_autoAttackIntervalMs * ( 1.f - haste / 100.f ) *
                                               ( hasStatusEffect( 9 ) ? 1.2f : 1.f ) );
  if( now < m_lastAttack + interval )
    return;

  // These FATE attacks have no LUT potency. Preserve the strength of the default swing.
  const bool fateSwing = getFateId() && ( m_autoAttackId == 777 || m_autoAttackId == 878 || m_autoAttackId == 1325 );
  const uint16_t fallbackPotency = fateSwing ? 110 : 0;
  if( Common::Service< World::Manager::ActionMgr >::ref().handleTargetedAction( *this, m_autoAttackId, pTarget->getId(), 0,
                                                                              fallbackPotency ) )
    m_lastAttack = now;
}

void BNpc::calculateStats()
{
  auto level = getLevel();
  auto job = static_cast< uint8_t >( getClass() );

  auto& exdData = Common::Service< Data::ExdData >::ref();

  auto classInfo = exdData.getRow< Excel::ClassJob >( job );
  auto paramGrowthInfo = exdData.getRow< Excel::ParamGrow >( level );

  // Spell costs scale with ParamGrow.Mp, even for actors without a player job.
  m_maxMp = paramGrowthInfo->data().Mp;
  if( m_mp > m_maxMp )
    m_mp = m_maxMp;

  float base = Math::CalcStats::calculateBaseStat( *this );

  auto str = static_cast< uint32_t >( base * ( static_cast< float >( classInfo->data().STR ) / 100 ) );
  auto dex = static_cast< uint32_t >( base * ( static_cast< float >( classInfo->data().DEX ) / 100 ) );
  auto vit = static_cast< uint32_t >( base * ( static_cast< float >( classInfo->data().VIT ) / 100 ) );
  auto inte = static_cast< uint32_t >( base * ( static_cast< float >( classInfo->data().INT_ ) / 100 ) );
  auto mnd = static_cast< uint32_t >( base * ( static_cast< float >( classInfo->data().MND ) / 100 ) );
  auto pie = static_cast< uint32_t >( base * ( static_cast< float >( classInfo->data().PIE ) / 100 ) );

  setStatValue( BaseParam::Strength, str );
  setStatValue( BaseParam::Dexterity, dex );
  setStatValue( BaseParam::Vitality, vit );
  setStatValue( BaseParam::Intelligence, inte );
  setStatValue( BaseParam::Mind, mnd );
  setStatValue( BaseParam::Piety, pie );

  auto determination = static_cast< uint32_t >( base );
  auto skillSpeed = static_cast< uint32_t >( paramGrowthInfo->data().ParamBase );
  auto spellSpeed = static_cast< uint32_t >( paramGrowthInfo->data().ParamBase );
  auto accuracy = static_cast< uint32_t >( paramGrowthInfo->data().ParamBase );
  auto critHitRate = static_cast< uint32_t >( paramGrowthInfo->data().ParamBase );

  setStatValue( BaseParam::Determination, determination );
  setStatValue( BaseParam::Accuracy, accuracy );
  setStatValue( BaseParam::SkillSpeed, skillSpeed );
  setStatValue( BaseParam::SpellSpeed, spellSpeed );
  setStatValue( BaseParam::CriticalHit, critHitRate );

  setStatValue( BaseParam::AttackPower, str );
  setStatValue( BaseParam::AttackMagicPotency, inte );
  setStatValue( BaseParam::HealingMagicPotency, mnd );
}

void BNpc::updateAggroTarget()
{
  auto highestAggro = hateListGetHighest();
  if( highestAggro && getTargetId() != highestAggro->getId() )
  {
    aggro( highestAggro );
  }
}

uint32_t BNpc::stunDurationMs( uint32_t baseMs, uint64_t now ) const
{
  if( now >= m_stunResistanceUntil )
    return baseMs;
  // Shared between all attackers. Halve in whole seconds (6, 3, 1, immune).
  return ( ( baseMs / 1000 ) >> m_stunCount ) * 1000;
}

void BNpc::recordStun( uint64_t now )
{
  m_stunCount = now >= m_stunResistanceUntil ? 1 : std::min< uint8_t >( 3, m_stunCount + 1 );
  m_stunResistanceUntil = now + 60000;
}

uint32_t BNpc::getRank() const
{
  return m_rank;
}

uint32_t BNpc::getBoundInstanceId() const
{
  return m_boundInstanceId;
}

BNpcType BNpc::getBNpcType() const
{
  return m_bnpcType;
}

uint32_t BNpc::getLayoutId() const
{
  return m_layoutId;
}

void BNpc::init()
{
  m_hazard = AI::DungeonHazard::find( getTerritoryTypeId(), getBNpcNameId(), getBNpcBaseId() );
  // Pharos creates these traps from dormant layouts in the instance script.
  // Limit them to the stairs since the same helpers also run boss mechanics.
  if( getTerritoryTypeId() == 160 )
  {
    if( getLayoutId() >= 4378204 && getLayoutId() <= 4378213 )
      m_hazard = { 1669, 70, 10, 0, 11100 };
    else if( getLayoutId() == 4392443 )
      m_hazard = { 1547, 100, 9, 700, 0 };
    else if( getLayoutId() == 4391141 || getLayoutId() == 4489396 )
      m_hazard = { 1668, 80, 8, 0, 4000 };
  }
  if( isDungeonHazard() )
  {
    setFlag( PassiveObject );
    if( !m_hazard.singleUse() )
    {
      setFlag( Untargetable );
      setInvincibilityType( InvincibilityIgnoreDamage );
    }
  }

  // Timeline weaponskills can run before the first combat controller tick.
  setTp( 1000 );
  m_maxHp = Math::CalcStats::calculateMaxHp( *getAsChara() );
  m_hp = m_maxHp;

  m_lastRoamTargetReachedTime = Common::Util::getTimeSeconds();

  std::shared_ptr< AI::GambitPack > pGambitPack{ nullptr };

  /*
  //setup a test gambit
  auto testGambitRule = AI::make_GambitRule( AI::make_TopHateTargetCondition(), Action::make_Action( getAsChara(), 88, 0 ), 5000 );
  auto testGambitRule1 = AI::make_GambitRule( AI::make_HPSelfPctLessThanTargetCondition( 50 ), Action::make_Action( getAsChara(), 120, 0 ), 5000 );

  auto gambitPack = AI::make_GambitRuleSetPack();
  gambitPack->addRule( AI::make_TopHateTargetCondition(), Action::make_Action( getAsChara(), 88, 0 ), 5000 );
  gambitPack->addRule( AI::make_HPSelfPctLessThanTargetCondition( 50 ), Action::make_Action( getAsChara(), 120, 0 ), 10000 );
  m_pGambitPack = gambitPack;


  auto gambitPack = AI::make_GambitTimeLinePack( -1 );
  gambitPack->addTimeLine( AI::make_TopHateTargetCondition(), Action::make_Action( getAsChara(), 88, 0 ), 2 );
  gambitPack->addTimeLine( AI::make_TopHateTargetCondition(), Action::make_Action( getAsChara(), 89, 0 ), 4 );
  gambitPack->addTimeLine( AI::make_TopHateTargetCondition(), Action::make_Action( getAsChara(), 90, 0 ), 6 );
  gambitPack->addTimeLine( AI::make_TopHateTargetCondition(), Action::make_Action( getAsChara(), 91, 0 ), 8 );
  gambitPack->addTimeLine( AI::make_TopHateTargetCondition(), Action::make_Action( getAsChara(), 92, 0 ), 10 );
  gambitPack->addTimeLine( AI::make_TopHateTargetCondition(), Action::make_Action( getAsChara(), 81, 0 ), 12 );
  gambitPack->addTimeLine( AI::make_TopHateTargetCondition(), Action::make_Action( getAsChara(), 82, 0 ), 14 );
  m_pGambitPack = gambitPack;
  */
  if( !m_pController )
    m_pController = std::make_unique< AI::Controller::BNpcOverworldController >( *this );

  m_pController->setGambitPack( pGambitPack );
  m_pController->initialize();
  m_controllerInitialized = true;
}

void BNpc::initFsm()
{
  // todo: assign controller based on mob type
}

void BNpc::processGambits( uint64_t tickCount )
{
  // todo: should this be handled by Controller instead of BNpc?
  m_tp = 1000;
  if( m_pGambitPack )
    m_pGambitPack->update( *this, tickCount );
}

uint32_t BNpc::getLastRoamTargetReachedTime() const
{
  return m_lastRoamTargetReachedTime;
}

void BNpc::setLastRoamTargetReachedTime( uint32_t time )
{
  m_lastRoamTargetReachedTime = time;
}

std::shared_ptr< Common::BNPCData > BNpc::getInstanceObjectInfo() const
{
  return m_pInfo;
}

void BNpc::setRoamTargetReached( bool reached )
{
  m_roamTargetReached = reached;
}

bool BNpc::isRoamTargetReached() const
{
  return m_roamTargetReached;
}

void BNpc::setRoamTargetPos( const Vector3& targetPos )
{
  m_roamPos = targetPos;
}

const Common::Vector3& BNpc::getRoamTargetPos() const
{
  return m_roamPos;
}

const Common::Vector3& BNpc::getSpawnPos() const
{
  return m_spawnPos;
}

float BNpc::getSpawnRot() const
{
  return m_spawnRot;
}

bool BNpc::getCanSwapTarget()
{
  return m_canSwapTarget;
}

void BNpc::setCanSwapTarget( bool value )
{
  m_canSwapTarget = value;

  if( m_canSwapTarget )// todo: only call on global server tick
  {
    updateAggroTarget();
  }
}

void BNpc::setPos( float x, float y, float z, bool broadcastUpdate, bool sendPacketToSelf )
{
  Chara::setPos( x, y, z, broadcastUpdate, sendPacketToSelf );
}

void BNpc::setPos( const Vector3& pos, bool broadcastUpdate, bool sendPacketToSelf )
{
  setPos( pos.x, pos.y, pos.z, broadcastUpdate, sendPacketToSelf );
}

void BNpc::toggleNameHidden( bool hidden )
{
  // todo: should we really be handling flag setting here?
  if( hidden )
    m_flags |= BNpcFlag::Untargetable;
  else
    m_flags &= ~BNpcFlag::Untargetable;

  GameObject::toggleNameHidden( hidden );
}
