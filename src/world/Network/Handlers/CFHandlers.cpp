#include <Common.h>
#include <Network/CommonNetwork.h>
#include <Network/GamePacket.h>
#include <Network/PacketContainer.h>
#include <Exd/ExdData.h>
#include <Service.h>
#include <Network/PacketDef/Zone/ClientZoneDef.h>

#include "Manager/TerritoryMgr.h"
#include "Manager/PlayerMgr.h"
#include "Territory/InstanceContent.h"

#include "Network/GameConnection.h"
#include "Network/PacketWrappers/ServerNoticePacket.h"
#include "Network/PacketWrappers/ConditionPacket.h"

#include "ContentFinder/ContentFinder.h"

#include "Session.h"

using namespace Sapphire::Common;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets;
using namespace Sapphire::World::Manager;


void Sapphire::Network::GameConnection::cfRequestPenalties( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  auto dutyInfoPacket = makeZonePacket< Server::FFXIVIpcResponsePenalties >( player.getId() );
  auto penaltyMinutes = player.getCFPenaltyMinutes();
  if( penaltyMinutes > 255 )
  {
    // cap it since it's uint8_t in packets
    penaltyMinutes = 255;
  }
  dutyInfoPacket->data().penalties[ 0 ] = static_cast< uint8_t >( penaltyMinutes ); //TODO: What is the second array for?
  queueOutPacket( dutyInfoPacket );
}

void Sapphire::Network::GameConnection::requestBonus( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  auto inNeedsPacket = makeZonePacket< Server::FFXIVIpcContentBonus >( player.getId() );
  // 3.3 role indicators observed in the offline reference captures. There
  // is no live matchmaking population from which to compute shortages.
  static_assert( sizeof( Server::FFXIVIpcContentBonus ) == 16 );
  constexpr uint8_t roles[] = { 1, 1, 1, 1, 1, 1, 0, 1, 1, 0 };
  std::copy( std::begin( roles ), std::end( roles ), inNeedsPacket->data().bonusRoles );
  queueOutPacket( inNeedsPacket );
}

void Sapphire::Network::GameConnection::findContent( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcFindContent >( inPacket );
  auto& contentFinder = Common::Service< World::ContentFinder >::ref();
  contentFinder.registerContentRequest( player, packet.data().territoryType, packet.data().flags );
}

void Sapphire::Network::GameConnection::find5Contents( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcFind5Contents >( inPacket );
  std::vector< uint32_t > territories;
  for( const auto type : packet.data().territoryTypes )
  {
    if( type )
      territories.push_back( type );
  }
  Common::Service< World::ContentFinder >::ref().registerContentsRequest( player, territories, packet.data().flags );
}

void Sapphire::Network::GameConnection::findContentAsRandom( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  auto& contentFinder = Common::Service< World::ContentFinder >::ref();
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcFindContentAsRandom >( inPacket );
  contentFinder.registerRandomContentRequest( player, packet.data().randomContentType, packet.data().flags );
}

void Sapphire::Network::GameConnection::cancelFindContent( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcCancelFindContent >( inPacket );

  PlayerMgr::sendDebug( player, "CancelFindContent: reason: {}", packet.data().cause );
  auto& contentFinder = Common::Service< World::ContentFinder >::ref();
  contentFinder.withdraw( player );

}

void Sapphire::Network::GameConnection::acceptContent( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcAcceptContent >( inPacket );

  auto& contentFinder = Common::Service< World::ContentFinder >::ref();

  if( packet.data().accept == 0 )
    contentFinder.accept( player );
  else
    contentFinder.withdraw( player );
}

void Sapphire::Network::GameConnection::mvpRequest( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcMvpRequest >( inPacket );
  const auto zone = Service< TerritoryMgr >::ref().getTerritoryByGuId( player.getTerritoryId() );
  const auto duty = zone ? zone->getAsInstanceContent() : nullptr;
  if( duty && packet.data().directorId == duty->getDirectorId() )
  {
    duty->submitCommendation( player, packet.data().characterId );
  }
}
