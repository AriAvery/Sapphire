#include "MountAction.h"
#include <Actor/Player.h>

#include <Manager/PlayerMgr.h>
#include <Manager/MgrUtil.h>

#include <Network/GamePacket.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>

#include <Service.h>
#include <Util/UtilMath.h>

#include "WorldServer.h"
#include "Session.h"

using namespace Sapphire;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::World::Action;
using namespace Sapphire::World::Manager;

MountAction::MountAction( Sapphire::Entity::CharaPtr source, uint16_t mountId, uint32_t sequence,
                          std::shared_ptr< Excel::ExcelStruct< Excel::Action > > actionData ) :
  Action::Action( source, 4, sequence, actionData ),
  m_mountId( mountId )
{
  m_actionKind = Common::ActionKind::ACTION_KIND_MOUNT;
}

bool MountAction::preCheck( RequestFailure* )
{
  // todo: check if mount is unlocked
  return m_pSource->isPlayer();
}

void MountAction::start()
{
  assert( m_pSource );

  m_startTime = Common::Util::getTimeMs();

  auto player = m_pSource->getAsPlayer();

  auto castPacket = makeZonePacket< FFXIVIpcActorCast >( m_pSource->getId() );
  auto& data = castPacket->data();

  data.Action = static_cast< uint16_t >( m_id );
  data.ActionKind = m_actionKind;
  data.ActionKey = m_mountId;
  data.CastTime = m_castTimeMs / 1000.f;
  data.Target = player->getId();
  data.BallistaEntityId = Common::INVALID_GAME_OBJECT_ID;

  auto pos = m_pSource->getPos();
  data.TargetPos[ 0 ] = Common::Util::floatToUInt16( pos.x );
  data.TargetPos[ 1 ] = Common::Util::floatToUInt16( pos.y );
  data.TargetPos[ 2 ] = Common::Util::floatToUInt16( pos.z );
  data.Dir = m_pSource->getRot();
  server().queueForPlayers( m_pSource->getInRangePlayerIds( true ), castPacket );
  player->setCondition( Common::PlayerCondition::Casting );
}

void MountAction::execute()
{
  assert( m_pSource );

  m_pSource->getAsPlayer()->removeCondition( Common::PlayerCondition::Casting );
  m_actionResultBuilder->mount( m_pSource, m_mountId );
  m_actionResultBuilder->sendActionResults( { m_pSource } );
}