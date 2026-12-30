#include "EventObject.h"

#include "Territory/InstanceContent.h"
#include <Navi/NaviProvider.h>
#include "Actor/Player.h"

#include <Logging/Logger.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Network/CommonActorControl.h>
#include <Network/Util/PacketUtil.h>
#include <Util/UtilMath.h>

#include <Service.h>

#include <utility>
#include "WorldServer.h"
#include "Session.h"
#include "Manager/MgrUtil.h"
#include "Manager/TerritoryMgr.h"
#include <Network/PacketWrappers/MoveActorPacket.h>

#include <Territory/InstanceObjectCache.h>

#include <datReader/DatCategories/InstanceObjectParser.h>

using namespace Sapphire;
using namespace Sapphire::Common;
using namespace Sapphire::Entity;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::Network::ActorControl;

// todo: i don't trust the overloads enough
template< typename TVec >
vec3 toVec3( const TVec& value )
{
  return { value.x, value.y, value.z };
}

vec3 applyRotation( vec3 value, const vec3& rotation )
{
  value = value * matrix4::rotateX( rotation.x );
  value = value * matrix4::rotateY( rotation.y );
  value = value * matrix4::rotateZ( rotation.z );
  return value;
}

vec3 applyTransform( vec3 value, const vec3& scale, const vec3& rotation, const vec3& translation )
{
  value.x *= scale.x;
  value.y *= scale.y;
  value.z *= scale.z;

  value = applyRotation( value, rotation );

  value.x += translation.x;
  value.y += translation.y;
  value.z += translation.z;

  return value;
}

vec3 scaleExtents( const vec3& extents, const vec3& scale )
{
  return { std::fabs( extents.x * scale.x ), std::fabs( extents.y * scale.y ), std::fabs( extents.z * scale.z ) };
}

float wrapAngle( float angle )
{
  return std::atan2( std::sin( angle ), std::cos( angle ) );
}

float toGameYaw( float yaw )
{
  return wrapAngle( -yaw );
}

float directionFromForward( const vec3& forward )
{
  return wrapAngle( std::atan2( forward.x, forward.z ) );
}

float composeCollisionRotation( const vec3& parentRotation, const vec3& localRotation )
{
  auto forward = applyRotation( vec3{ 0.0f, 0.0f, 1.0f }, localRotation );
  forward = applyRotation( forward, parentRotation );
  return directionFromForward( forward );
}

EventObject::EventObject( uint32_t actorId, uint32_t baseId, uint32_t boundInstanceId, uint32_t instanceId,
                          uint8_t initialState,
                          Vector3 pos, float rotation, const std::string& givenName,
                          uint8_t permissionInv ) :
  GameObject( ObjKind::EventObj ),
  m_boundInstanceId( boundInstanceId ),
  m_instanceId( instanceId ),
  m_state( initialState ),
  m_baseId( baseId ),
  m_name( givenName ),
  m_housingLink( 0 ),
  m_ownerId( INVALID_GAME_OBJECT_ID )
{
  m_initialPosition = pos;
  m_id = actorId;
  m_pos.x = pos.x;
  m_pos.y = pos.y;
  m_pos.z = pos.z;
  m_initialRotation = m_rot = rotation;
  m_permissionInvisibility = permissionInv;
}

void EventObject::setEventObjectType( EventObjectType type )
{
  m_eobjType = type;
}

uint32_t EventObject::getBoundInstanceId() const
{
  return m_boundInstanceId;
}

uint32_t EventObject::getBaseId() const
{
  return m_baseId;
}

float EventObject::getScale() const
{
  return m_scale;
}

void EventObject::setScale( float scale )
{
  if( !m_initialScale )
    m_initialScale = scale;
  m_scale = scale;

  if( m_collisionEnabled )
  {
    setCollisionEnabled( true );
  }
}

EventObject::OnTalkEventHandler EventObject::getOnTalkHandler() const
{
  return m_onTalkEventHandler;
}

void EventObject::setOnTalkHandler( EventObject::OnTalkEventHandler handler )
{
  m_onTalkEventHandler = std::move( handler );
}

void EventObject::setBoundInstanceId( uint32_t boundInstanceId )
{
  m_boundInstanceId = boundInstanceId;
}

uint8_t EventObject::getState() const
{
  return m_state;
}

void EventObject::setState( uint8_t state )
{
  m_state = state;
  Network::Util::Packet::sendActorControl( getInRangePlayerIds(), getId(), SetSharedGroupTimelineState, state, getId() );
}

void EventObject::setHousingLink( uint32_t housingLink )
{
  m_housingLink = housingLink;
}

uint32_t EventObject::getHousingLink() const
{
  return m_housingLink;
}

void EventObject::setParentInstance( Sapphire::TerritoryPtr instance )
{
  m_parentInstance = std::move( instance );
}

TerritoryPtr EventObject::getParentInstance() const
{
  return m_parentInstance;
}

void EventObject::spawn( PlayerPtr pTarget )
{
  auto spawnIndex = pTarget->getNextObjSpawnIndexForActorId( getId() );
  if( !pTarget->isObjSpawnIndexValid( spawnIndex ) )
    return;

  auto& server = Common::Service< World::WorldServer >::ref();
  auto eobjStatePacket = makeZonePacket< FFXIVIpcCreateObject >( getId(), pTarget->getId() );
  eobjStatePacket->data().Index = spawnIndex;
  eobjStatePacket->data().Kind = getObjKind();
  eobjStatePacket->data().Flag = m_spawnFlag;
  eobjStatePacket->data().BaseId = getBaseId();
  eobjStatePacket->data().LayoutId = getInstanceId();
  eobjStatePacket->data().FATE = m_fateId;
  if( m_fateId )
    eobjStatePacket->data().ContentId = Common::FATE_DIRECTOR_ID;
  const auto boundId = getBoundInstanceId();
  const bool pumpGroup = boundId == 3149745 || boundId == 3149747 || boundId == 4065604 || boundId == 4065628;
  const bool panelGroup = boundId == 3956106 || boundId == 3956104;
  eobjStatePacket->data().BindLayoutId = boundId;
  if( boundId && ( m_state == eDoorState::Open || m_state == eDoorState::Closed ||
                   ( getBaseId() == 2005058 && getInstanceId() == 5571069 ) ||
                   ( getBaseId() == 2005059 && getInstanceId() >= 5674998 && getInstanceId() <= 5675001 ) ||
                   pumpGroup || panelGroup || ( boundId == 3642033 && m_state == 10 ) ) )
    eobjStatePacket->data().SharedGroupTimelineState = panelGroup && m_state == 5 ? 11 : m_state;
  eobjStatePacket->data().OwnerId = getOwnerId();
  eobjStatePacket->data().Pos = getPos();
  eobjStatePacket->data().Scale = getScale();
  eobjStatePacket->data().EntityId = getId();
  eobjStatePacket->data().Dir = getRotUInt16();
  eobjStatePacket->data().OwnerId = getOwnerId();
  eobjStatePacket->data().PermissionInvisibility = getPermissionInvisibility();
  eobjStatePacket->data().Args = 0xE0;
  eobjStatePacket->data().Args2 = getAnimation(); // initial animation state
  eobjStatePacket->data().Args3 = getHousingLink();

  server.queueForPlayer( pTarget->getCharacterId(), eobjStatePacket );
  // A player may be beyond object range when a Castrum door opens.
  // CreateObject supplies the pose, the transition releases client collision.
  if( ( ( boundId == 4265914 || boundId == 3642010 ) && m_state == 7 ) ||
      ( boundId == 3642033 && m_state == 10 ) )
    Network::Util::Packet::sendActorControl( *pTarget, getId(), SetSharedGroupTimelineState, m_state, getId() );
  if( m_nameHidden )
    Network::Util::Packet::sendActorControl( *pTarget, getId(), ToggleNameHidden, 0 );
}


void EventObject::despawn( PlayerPtr pTarget )
{
  pTarget->freeObjSpawnIndexForActorId( getId() );
  pTarget->freePlayerSpawnId( getId() );
}

const std::string& EventObject::getName() const
{
  return m_name;
}

uint32_t EventObject::getInstanceId() const
{
  return m_instanceId;
}

void EventObject::setPermissionInvisibility( uint8_t permissionInvisibility )
{
  m_permissionInvisibility = permissionInvisibility;
  Network::Util::Packet::sendActorControl( getInRangePlayerIds(), getId(), DirectorEObjMod, permissionInvisibility );
}

uint32_t EventObject::getOwnerId() const
{
  return m_ownerId;
}

void EventObject::setRot( float rot )
{
  GameObject::setRot( rot );
  if( m_collisionEnabled )
    setCollisionEnabled( true );
}

void EventObject::setCollisionSurface( Navi::Surface surface, uint32_t targetActor )
{
  m_surface = surface;
  m_collisionTarget = targetActor;
  if( m_collisionEnabled )
    setCollisionEnabled( true );
}

void EventObject::setBarrier( bool closed, uint32_t targetActor )
{
  m_collisionTarget = targetActor;
  setCollisionEnabled( closed );
  if( m_collisionEnabled == closed && getPermissionInvisibility() != ( closed ? 0 : m_hideMask ) )
    setHidden( !closed );
}

void EventObject::setCollisionEnabled( bool enabled )
{
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto territory = teriMgr.getTerritoryByGuId( getTerritoryId() );
  auto pNavi = territory ? territory->getNaviProvider() : nullptr;
  if( !pNavi || !pNavi->getTileCache() || m_collision.empty() )
  {
    m_collisionEnabled = enabled;
    return;
  }

  auto& instanceObjCache = Common::Service< InstanceObjectCache >::ref();
  auto pBoundGroup = instanceObjCache.getSharedGroup( getTerritoryTypeId(), m_boundInstanceId );

  auto parentScale = vec3( m_scale, m_scale, m_scale );
  auto parentRotation = vec3( 0, m_rot, 0 );
  auto parentTranslation = toVec3( m_pos );

  const float delta = m_rot - m_initialRotation;
  const auto transformWorld = [&]( const vec3& point ) {
    const auto offset = applyRotation( { point.x - m_initialPosition.x, point.y - m_initialPosition.y, point.z - m_initialPosition.z },
                                       { 0.f, delta, 0.f } );
    return vec3( m_pos.x + offset.x, m_pos.y + offset.y, m_pos.z + offset.z );
  };
  if( pBoundGroup )
  {
    const auto& transform = pBoundGroup->header.Transformation;
    const auto factor = m_initialScale ? m_scale / m_initialScale : 1.f;
    parentScale = { transform.Scale.x * factor, transform.Scale.y * factor, transform.Scale.z * factor };
    parentRotation = transform.Rotation;
    parentRotation.y += delta;
    parentTranslation = transformWorld( toVec3( transform.Translation ) );
  }

  bool success = true;
  for( auto& collision : m_collision )
  {
    const auto local = collision.m_useParentTransformation;
    const auto scale = local ? parentScale : vec3( m_scale, m_scale, m_scale );
    const auto pos = local ? applyTransform( toVec3( collision.m_pos ), parentScale, parentRotation, parentTranslation ) :
                             transformWorld( toVec3( collision.m_pos ) );
    const auto surface = m_surface != Navi::Surface{} ? m_surface :
      ( collision.m_type == EventObjectCollisionType::Box ? Navi::Surface::Door : Navi::Surface::Obstacle );
    if( collision.m_type == EventObjectCollisionType::Box )
    {
      const auto& shape = collision.m_shape.box;
      const auto box = scaleExtents( vec3( shape.width, shape.height, shape.depth ), scale );
      const auto yaw = local ? composeCollisionRotation( parentRotation, toVec3( collision.m_rot ) ) : collision.m_rot.y + delta;
      success &= pNavi->toggleBox( collision.m_obstacleRef, { pos.x, pos.y, pos.z }, { box.x, box.y, box.z },
                                   yaw, enabled, surface, m_collisionTarget );
    }
    else if( collision.m_type == EventObjectCollisionType::Cylinder || collision.m_type == EventObjectCollisionType::Sphere )
    {
      const bool sphere = collision.m_type == EventObjectCollisionType::Sphere;
      const auto radius = ( sphere ? collision.m_shape.sphere.radius : collision.m_shape.cylinder.radius ) *
                          std::max( std::abs( scale.x ), std::abs( scale.z ) );
      const auto height = ( sphere ? 2.f * collision.m_shape.sphere.radius : collision.m_shape.cylinder.height ) * std::abs( scale.y );
      success &= pNavi->toggleObstacle( collision.m_obstacleRef, { pos.x, pos.y - height * 0.5f, pos.z },
                                        radius, height, enabled, surface, m_collisionTarget );
    }
  }
  if( success )
    m_collisionEnabled = enabled;
  else
    Logger::error( "Failed to update collision for EObj {}", m_instanceId );
}

void EventObject::addCollisionBox( Common::Vector3 pos, float rot, float width, float height, float depth )
{
  EventObjectCollision collision{};
  collision.m_type = EventObjectCollisionType::Box;
  collision.m_pos = pos;
  collision.m_rot = Common::Vector3( 0.f, rot, 0.f );
  collision.m_shape.box.width = width;
  collision.m_shape.box.height = height;
  collision.m_shape.box.depth = depth;
  collision.m_useParentTransformation = false;

  m_collision.push_back( collision );
}

void EventObject::addCollisionBox( Common::Vector3 pos, Common::Vector3 rot, float width, float height, float depth )
{
  EventObjectCollision collision{};
  collision.m_type = EventObjectCollisionType::Box;
  collision.m_pos = pos;
  collision.m_rot = rot;
  collision.m_shape.box.width = width;
  collision.m_shape.box.height = height;
  collision.m_shape.box.depth = depth;
  collision.m_useParentTransformation = true;

  m_collision.push_back( collision );
}

void EventObject::addCollisionCylinder( Common::Vector3 pos, float radius, float height )
{
  EventObjectCollision collision{};
  collision.m_type = EventObjectCollisionType::Cylinder;
  collision.m_pos = pos;
  collision.m_shape.cylinder.radius = radius;
  collision.m_shape.cylinder.height = height;
  collision.m_useParentTransformation = true;

  m_collision.push_back( collision );
}

void EventObject::addCollisionSphere( Common::Vector3 pos, float radius )
{
  EventObjectCollision collision{};
  collision.m_type = EventObjectCollisionType::Sphere;
  collision.m_pos = pos;
  collision.m_shape.sphere.radius = radius;
  collision.m_useParentTransformation = true;

  m_collision.push_back( collision );
}

const std::vector< EventObjectCollision >& EventObject::getCollisionData() const
{
  return m_collision;
}

void EventObject::setAnimation( uint32_t animation )
{
  m_animation = animation;

  // Keep the stored mask consistent with Args2 on CreateObject for later arrivals.
  const auto mask = static_cast< uint16_t >( animation );
  Network::Util::Packet::sendActorControl( getInRangePlayerIds(), getId(), SynchronizeSharedGroupTimelines, mask, mask );
}

uint32_t EventObject::getAnimation() const
{
  return m_animation;
}

bool EventObject::isCollisionEnabled() const
{
  return m_collisionEnabled;
}

void EventObject::setPos( float x, float y, float z, bool broadcastUpdate, bool sendPacketToSelf )
{
  GameObject::setPos( x, y, z, broadcastUpdate, sendPacketToSelf );

  uint8_t dirS1 = Common::Util::floatToUInt8Rot( getRot() );

  auto movePacket = std::make_shared< MoveActorPacket >( *this, 0x3A, 0, 0, dirS1 );
  server().queueForPlayers( getInRangePlayerIds(), movePacket );

  // update collision boxes if moved
  if( m_collisionEnabled )
  {
    setCollisionEnabled( true );
  }
}

void EventObject::setPos( const Common::Vector3& pos, bool broadcastUpdate, bool sendPacketToSelf )
{
  setPos( pos.x, pos.y, pos.z, broadcastUpdate, sendPacketToSelf );
}
