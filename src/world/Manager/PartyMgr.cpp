#include <Common.h>
#include <Exd/ExdData.h>
#include <Service.h>
#include <algorithm>
#include <type_traits>

#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Network/PacketContainer.h>
#include <Network/CommonActorControl.h>
#include <Network/PacketWrappers/ActorControlSelfPacket.h>

#include "Network/GameConnection.h"

#include "PartyMgr.h"
#include "xiv_offline/OfflineParty.h"
#include "Notifications/PlayerEvents.h"
#include "Notifications/InstanceEvents.h"
#include "Territory/InstanceContent.h"
#include "Notifications/SessionEvents.h"
#include "WorldServer.h"
#include "ChatChannelMgr.h"
#include "PlayerMgr.h"

#include "Session.h"

#include "Actor/Player.h"
#include "Actor/BNpc.h"
#include "Manager/TerritoryMgr.h"
#include "Territory/Territory.h"

#include "Network/PacketWrappers/PcPartyUpdatePacket.h"
#include "Network/PacketWrappers/PartyPosPacket.h"

using namespace Sapphire;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

void PartyMgr::formDutyParty( uint32_t instance, const std::vector< Entity::PlayerPtr >& members )
{
  // Keep existing parties intact. Only a group of solo applicants needs a new roster.
  constexpr auto capacity = std::extent_v< decltype( FFXIVIpcUpdateParty::Member ) >;
  if( !instance || members.size() < 2 || members.size() > capacity ||
      std::any_of( members.begin(), members.end(), []( const auto& member ) { return !member || member->getPartyId(); } ) )
  {
    return;
  }

  auto party = getParty( createParty() );
  party->DutyInstance = instance;
  party->LeaderId = members.front()->getId();
  party->PartyCount = static_cast< uint8_t >( members.size() );
  auto& chat = Common::Service< ChatChannelMgr >::ref();
  for( const auto& member : members )
  {
    party->MemberId.push_back( member->getId() );
    member->setPartyId( party->PartyID );
    const auto status = member->getId() == party->LeaderId ? Common::OnlineStatus::PartyLeader : Common::OnlineStatus::PartyMember;
    member->addOnlineStatus( std::vector{ status } );
    chat.addToChannel( party->ChatChannel, *member );
  }
  // onMoveZone sends the roster and status masks as each player arrives.
}

void PartyMgr::onDutyExit( const Notifications::InstancePlayerRemoved& event )
{
  auto party = getParty( event.player.getPartyId() );
  if( party && party->DutyInstance && party->DutyInstance == event.instance.getGuId() )
  {
    leaveDutyParty( *party, event.player );
  }
}

void PartyMgr::leaveDutyParty( Party& party, Entity::Player& player )
{
  removeMember( party, player.getAsPlayer() );
  player.removeOnlineStatus( { Common::OnlineStatus::PartyMember, Common::OnlineStatus::PartyLeader } );
  if( player.isConnected() )
  {
    auto& server = Common::Service< World::WorldServer >::ref();
    server.queueForPlayer( player.getCharacterId(), makeZonePacket< FFXIVIpcUpdateParty >( player.getId() ) );
  }

  party.PartyCount = static_cast< uint8_t >( party.MemberId.size() );
  if( party.MemberId.empty() )
  {
    removeParty( party.PartyID );
    return;
  }

  if( party.LeaderId == player.getId() )
  {
    party.LeaderId = party.MemberId.front();
    if( auto leader = getPartyLeader( party ) )
    {
      leader->removeOnlineStatus( Common::OnlineStatus::PartyMember );
      leader->addOnlineStatus( std::vector{ Common::OnlineStatus::PartyLeader } );
    }
  }
  sendPartyUpdate( party );
}

void PartyMgr::onJoin( Entity::Player& joiner, Entity::Player& inviter )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto& ccMgr = Common::Service< World::Manager::ChatChannelMgr >::ref();

  auto& inviteePlayer = joiner;
  auto& invitingPlayer = inviter;

  if( inviteePlayer.getPartyId() != 0 )
  {
    Logger::error( "Player#{} already in a party, cannot be invited!!", inviteePlayer.getId() );
    return;
  }

  uint64_t partyId;
  // if there is no party yet, one has to be created
  PartyPtr party;
  if( inviteePlayer.getPartyId() == 0 && invitingPlayer.getPartyId() == 0 )
  {
    partyId = createParty();
    party = getParty( partyId );
    assert( party );

    inviteePlayer.setPartyId( partyId );
    inviteePlayer.addOnlineStatus( Common::OnlineStatus::PartyMember );
    invitingPlayer.setPartyId( partyId );
    invitingPlayer.addOnlineStatus( Common::OnlineStatus::PartyLeader );

    ccMgr.addToChannel( party->ChatChannel, invitingPlayer );
    ccMgr.addToChannel( party->ChatChannel, inviteePlayer );

    party->MemberId.push_back( invitingPlayer.getId() );
    party->MemberId.push_back( inviteePlayer.getId() );
    party->PartyCount = 2;
    party->LeaderId = invitingPlayer.getId();
  }
  else if( inviteePlayer.getPartyId() == 0 )
  {
    partyId = invitingPlayer.getPartyId();
    party = getParty( partyId );

    constexpr auto capacity = std::extent_v< decltype( FFXIVIpcUpdateParty::Member ) >;
    if( !party || party->DutyInstance || party->MemberId.size() >= capacity )
      return;

    inviteePlayer.setPartyId( partyId );
    inviteePlayer.addOnlineStatus( Common::OnlineStatus::PartyMember );

    ccMgr.addToChannel( party->ChatChannel, inviteePlayer );

    party->MemberId.push_back( inviteePlayer.getId() );
    party->PartyCount++;
  }

  auto pcUpdateParty = makePcPartyUpdate( invitingPlayer, inviteePlayer, UpdateStatus::JOINED, party->PartyCount );
  auto members = getPartyMembers( *party );
  sendPartyUpdate( *party );
  for( const auto& member : members )
  {
    server.queueForPlayer( member->getCharacterId(), pcUpdateParty );
  }
}

void PartyMgr::onLeave( Sapphire::Entity::Player& leavingPlayer )
{
  auto& server = Common::Service< World::WorldServer >::ref();

  auto party = getParty( leavingPlayer.getPartyId() );
  assert( party );

  auto leadingPlayer = getPartyLeader( *party );
  assert( leadingPlayer );

  if( !leadingPlayer )
    return;

  // Companions have no network session and cannot take over as leader.
  const auto isCompanion = []( uint32_t id ) { return OfflineParty::find( id ) != nullptr; };
  if( party->PartyCount == 2 ||
      ( party->LeaderId == leavingPlayer.getId() &&
        std::any_of( party->MemberId.begin(), party->MemberId.end(), isCompanion ) ) )
  {
    onDisband( *leadingPlayer );
  }
  else
  {
    auto members = getPartyMembers( *party );
    removeMember( *party, leavingPlayer.getAsPlayer() );

    uint32_t newLeaderId = 0;
    for( const auto& member : members )
    {
      if( member->getId() == leavingPlayer.getId() )
      {
        member->removeOnlineStatus( {
          Common::OnlineStatus::PartyMember,
          Common::OnlineStatus::PartyLeader
        } );

        server.queueForPlayer( leavingPlayer.getCharacterId(),
                               makeZonePacket< FFXIVIpcUpdateParty >( leavingPlayer.getId() ) );
        server.queueForPlayer( member->getCharacterId(), makePcPartyUpdate( leadingPlayer, nullptr,
                                                                            UpdateStatus::KICK_SELF,
                                                                            party->PartyCount ) );
      }
      else
      {
        if( leavingPlayer.getId() == party->LeaderId )
        {
          newLeaderId = party->MemberId[ 0 ];
          auto pPlayer = playerMgr().getPlayer( newLeaderId );
          if( !pPlayer || !pPlayer->isConnected() )
            continue;
          pPlayer->addOnlineStatus( Common::OnlineStatus::PartyLeader );
          server.queueForPlayer( member->getCharacterId(), makePcPartyUpdate( leavingPlayer, *pPlayer,
                                                                              UpdateStatus::LEAVELEADER_LEAVED_MEMBER,
                                                                              party->PartyCount ) );
        }
        else
        {
          server.queueForPlayer( member->getCharacterId(), makePcPartyUpdate( leavingPlayer,
                                                                              UpdateStatus::LEAVE_MEMBER,
                                                                              party->PartyCount ) );
        }
      }
    }
    if( newLeaderId != 0 )
      party->LeaderId = newLeaderId;
    party->PartyCount--;
    sendPartyUpdate( *party );
  }
}

void PartyMgr::onDisband( Entity::Player& disbandingPlayer )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto party = getParty( disbandingPlayer.getPartyId() );
  assert( party );

  auto members = getPartyMembers( *party );
  for( const auto& member : members )
  {
    removeMember( *party, member );
    member->removeOnlineStatus( { Common::OnlineStatus::PartyMember, Common::OnlineStatus::PartyLeader } );
    server.queueForPlayer( member->getCharacterId(), {
                             makePcPartyUpdate( disbandingPlayer, disbandingPlayer, UpdateStatus::DISBAND,
                                                party->PartyCount ),
                             makeZonePacket< FFXIVIpcUpdateParty >( member->getId() )
                           } );
  }

  removeParty( party->PartyID );
}

void PartyMgr::onMoveZone( const Notifications::PlayerTerritoryChanged& event )
{
  const auto& movingPlayer = event.player;
  if( movingPlayer.getPartyId() == 0 )
    return;
  auto party = getParty( movingPlayer.getPartyId() );
  assert( party );
  sendPartyUpdate( *party );
}

void PartyMgr::onMemberDisconnect( const Notifications::PlayerLoggedOut& event )
{
  auto& disconnectingPlayer = event.player;
  if( disconnectingPlayer.getPartyId() == 0 )
    return;

  auto& server = Common::Service< World::WorldServer >::ref();
  auto party = getParty( disconnectingPlayer.getPartyId() );
  assert( party );
  if( party->DutyInstance )
  {
    leaveDutyParty( *party, disconnectingPlayer );
    return;
  }
  auto members = getPartyMembers( *party );
  auto pLeader = getPartyLeader( *party );

  bool anyMembersOnline = false;

  for( const auto& member : members )
  {
    if( member->isConnected() )
    {
      anyMembersOnline = true;
      break;
    }
  }

  // if there are no party members online, destroy the party
  if( !anyMembersOnline )
    return onDisband( *pLeader );

  for( const auto& member : members )
  {
    // TODO: 2nd argument here makes it automatically send passing leadership message
    server.queueForPlayer( member->getCharacterId(), {
                             makePcPartyUpdate( disconnectingPlayer, UpdateStatus::OFFLINE_MEMBER, party->PartyCount ),
                             makeZonePacket< FFXIVIpcUpdateParty >( member->getId() )
                           } );
  }

  sendPartyUpdate( *party );
}

void PartyMgr::onMemberRejoin( Entity::Player& joiningPlayer )
{
  auto party = getParty( joiningPlayer.getPartyId() );
  assert( party );

  // TODO: do we need a party update here? move zone handler already handles it
}

void PartyMgr::onKick( const Entity::Player& kickedPlayer, const Entity::Player& leader )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto party = getParty( leader.getPartyId() );
  assert( party );
  auto pLeader = getPartyLeader( *party );
  auto members = getPartyMembers( *party );

  if( party->PartyCount == 2 )
  {
    onDisband( *pLeader );
  }
  else
  {
    for( const auto& member : members )
    {
      if( kickedPlayer.getId() == member->getId() )
      {
        removeMember( *party, member );
        member->removeOnlineStatus( Common::OnlineStatus::PartyMember );

        server.queueForPlayer( member->getCharacterId(), {
                                 makePcPartyUpdate( *pLeader, *member, UpdateStatus::KICK_SELF, party->PartyCount ),
                                 makeZonePacket< FFXIVIpcUpdateParty >( member->getId() )
                               } );
      }
      else
      {
        server.queueForPlayer( member->getCharacterId(),
                               makePcPartyUpdate( kickedPlayer, UpdateStatus::KICK_MEMBER, party->PartyCount ) );
      }
    }
    party->PartyCount--;
    sendPartyUpdate( *party );
  }
}

void PartyMgr::onChangeLeader( Entity::Player& newLeader, Entity::Player& oldLeader )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto party = getParty( oldLeader.getPartyId() );

  for( auto memberId : party->MemberId )
  {
    if( memberId == newLeader.getId() )
    {
      newLeader.addOnlineStatus( Common::OnlineStatus::PartyLeader );
      // this is not ideal, probably better to have a function which can add
      // and remove at the same time so packets are only triggered once
      oldLeader.addOnlineStatus( Common::OnlineStatus::PartyMember );
      oldLeader.removeOnlineStatus( Common::OnlineStatus::PartyLeader );

      party->LeaderId = newLeader.getId();
      break;
    }
  }

  auto members = getPartyMembers( *party );
  for( auto& member : members )
  {
    auto pcUpdateParty = makePcPartyUpdate( oldLeader, newLeader, UpdateStatus::CHANGELEADER, party->PartyCount );
    server.queueForPlayer( member->getCharacterId(), pcUpdateParty );
  }

  sendPartyUpdate( *party );
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////

uint64_t PartyMgr::createParty()
{
  auto& chatChannelMgr = Common::Service< ChatChannelMgr >::ref();
  auto party = std::make_shared< Party >();
  party->PartyID = getNextPartyId();
  party->ChatChannel = chatChannelMgr.createChatChannel( Common::ChatChannelType::PartyChat );
  m_partyIdMap[ party->PartyID ] = party;
  return party->PartyID;
}

uint64_t PartyMgr::getNextPartyId()
{
  return ++m_maxPartyId;
}

PartyPtr PartyMgr::getParty( uint64_t partyId )
{
  auto it = m_partyIdMap.find( partyId );
  if( it != m_partyIdMap.end() )
    return it->second;

  return nullptr;
}

std::vector< Entity::PlayerPtr > PartyMgr::getPartyMembers( Party& party )
{
  std::vector< Entity::PlayerPtr > members;

  auto& playerMgr = Common::Service< World::Manager::PlayerMgr >::ref();
  for( auto& memberId : party.MemberId )
  {
    if( memberId == 0 )
      continue;

    auto pPlayer = playerMgr.getPlayer( memberId );
    if( pPlayer )
      members.push_back( pPlayer );
  }
  return members;
}

Entity::PlayerPtr PartyMgr::getPartyLeader( Party& party )
{
  auto& playerMgr = Common::Service< World::Manager::PlayerMgr >::ref();

  if( party.LeaderId == 0 )
    return nullptr;

  auto pLeader = playerMgr.getPlayer( party.LeaderId );

  return pLeader;
}

void PartyMgr::updatePositions( uint64_t tick )
{
  if( tick < m_nextPositionUpdate )
    return;
  m_nextPositionUpdate = tick + 5000;
  auto& server = Common::Service< World::WorldServer >::ref();
  for( const auto& [ id, party ] : m_partyIdMap )
  {
    if( !party || party->PartyCount < 2 )
      continue;
    const auto members = getPartyMembers( *party );
    for( const auto& viewer : members )
      if( viewer->isConnected() && viewer->isLoadingComplete() && !OfflineParty::isCompanion( viewer->getId() ) )
        server.queueForPlayer( viewer->getCharacterId(), makePartyPos( *viewer, members ) );
  }
}

uint32_t PartyMgr::refreshBuddy( Entity::Player& owner )
{
  if( !Common::Service< PlayerMgr >::ref().findPlayer( owner.getId() ) )
    return UINT32_MAX;
  if( auto party = getParty( owner.getPartyId() ) )
    return sendPartyUpdate( *party, &owner );
  if( !owner.battleBuddy().active() )
  {
    Common::Service< World::WorldServer >::ref().queueForPlayer( owner.getCharacterId(),
      makeZonePacket< FFXIVIpcUpdateParty >( owner.getId() ) );
    return UINT32_MAX;
  }
  // A solo buddy needs a HUD roster, but no matchmaking or chat membership.
  Party display{ { owner.getId() }, m_maxPartyId + 1, 0, owner.getId(), 1 };
  return sendPartyUpdate( display, &owner );
}

namespace
{
  auto memberOnlineStatus( const Entity::Player& viewer, const Entity::Player& member )
  {
    const auto flags = member.getFullOnlineStatusMask();
    return makeActorControlSelf( viewer.getId(), Network::ActorControl::SetPartyMemberOnlineStatus,
                                 member.getId(), static_cast< uint32_t >( flags ), static_cast< uint32_t >( flags >> 32 ) );
  }
}

void PartyMgr::sendMemberOnlineStatus( const Entity::Player& member )
{
  auto party = getParty( member.getPartyId() );
  if( !party || std::find( party->MemberId.begin(), party->MemberId.end(), member.getId() ) == party->MemberId.end() )
  {
    return;
  }

  auto& players = Common::Service< PlayerMgr >::ref();
  auto& territories = Common::Service< TerritoryMgr >::ref();
  auto& server = Common::Service< World::WorldServer >::ref();
  for( const auto id : party->MemberId )
  {
    auto viewer = players.findPlayer( id );
    if( viewer && viewer->isConnected() && territories.isInstanceContentTerritory( viewer->getTerritoryTypeId() ) )
    {
      server.queueForPlayer( viewer->getCharacterId(), memberOnlineStatus( *viewer, member ) );
    }
  }
}

uint32_t PartyMgr::sendPartyUpdate( Party& party, const Entity::Player* buddyOwner )
{
  uint32_t buddySlot = UINT32_MAX;
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto partyMembers = getPartyMembers( party );
  std::vector< ZoneProtoDownPartyMember > entries;
  auto& server = Common::Service< World::WorldServer >::ref();

  for( const auto& member : partyMembers )
  {
    auto classJob = exdData.getRow< Excel::ClassJob >( static_cast< uint8_t >( member->getClass() ) );
    if( !classJob )
      continue;

    ZoneProtoDownPartyMember memberEntry{};

    memberEntry.ParentEntityId = Common::INVALID_GAME_OBJECT_ID;
    memberEntry.PetEntityId = Common::INVALID_GAME_OBJECT_ID;
    memberEntry.Hp = member->getHp();
    memberEntry.HpMax = member->getMaxHp();
    memberEntry.Mp = member->getMp();
    memberEntry.MpMax = member->getMaxMp();
    memberEntry.ClassJob = static_cast< uint8_t >( member->getClass() );
    memberEntry.Lv = member->getEffectiveLevel();
    memberEntry.ObjType = 4; // 1 PC, 2 Buddy ??
    memberEntry.TerritoryType = member->getTerritoryTypeId();
    memberEntry.Valid = 1;
    memberEntry.Tp = member->getTp();
    memberEntry.Role = classJob->data().Role;
    /*
    memberEntry.CharaId = member->getContentId();
    memberEntry.EntityId = member->getId();
    strcpy( memberEntry.Name, member->getName().c_str() );*/

    entries.push_back( memberEntry );
  }

  for( const auto& pMember : partyMembers )
  {
    size_t idx = 0;

    auto updatePartyPacket = makeZonePacket< FFXIVIpcUpdateParty >( pMember->getId() );
    auto& data = updatePartyPacket->data();
    data.PartyID = party.PartyID;
    data.LeaderIndex = getPartyLeaderIndex( party );
    data.ChatChannel = party.ChatChannel;
    data.PartyCount = party.PartyCount;

    for( const auto& member : partyMembers )
    {
      bool isConnected = member->isConnected();
      // if player is online and in the same zone as current member in party, display more data in partylist
      bool hasInfo = isConnected && member->getTerritoryId() == pMember->getTerritoryId();

      if( hasInfo )
      {
        data.Member[ idx ] = entries[ idx ];
      }

      data.Member[ idx ].CharaId = member->getCharacterId();
      data.Member[ idx ].EntityId = member->getId();
      strcpy( data.Member[ idx ].Name, member->getName().c_str() );

      idx++;
    }

    // Chocobos occupy display slots after PCs, never Party::MemberId.
    for( const auto& owner : partyMembers )
    {
      auto& buddy = owner->battleBuddy();
      if( !buddy.active() || idx >= std::size( data.Member ) )
        continue;
      auto zone = Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( owner->getTerritoryId() );
      auto bird = zone ? zone->getActiveBNpcByEntityId( buddy.actorId() ) : nullptr;
      if( !bird || bird->getBuddyOwner() != owner )
        continue;
      if( owner.get() == buddyOwner && owner == pMember )
      {
        buddySlot = static_cast< uint32_t >( idx );
      }

      auto& entry = data.Member[ idx++ ];
      const auto& name = owner->getBuddyName();
      strncpy( entry.Name, name.empty() ? "Chocobo" : name.c_str(), sizeof( entry.Name ) - 1 );
      entry.EntityId = bird->getId();
      entry.ParentEntityId = owner->getId();
      entry.PetEntityId = Common::INVALID_GAME_OBJECT_ID;
      entry.ObjType = 3;
      entry.BuddyCommand = buddy.stance();
      entry.Valid = owner->getTerritoryId() == pMember->getTerritoryId();
      entry.TerritoryType = owner->getTerritoryTypeId();
      entry.Lv = bird->getLevel();
      entry.Hp = bird->getHp();
      entry.HpMax = bird->getMaxHp();
      entry.Mp = bird->getMp();
      entry.MpMax = bird->getMaxMp();
      entry.Tp = bird->getTp();
      ++data.PartyCount;
    }
    // The last matched player can move to slot zero when the leader leaves.
    if( ( !party.DutyInstance && partyMembers.size() < 2 ) ||
        !Common::Service< TerritoryMgr >::ref().isInstanceContentTerritory( pMember->getTerritoryTypeId() ) )
    {
      server.queueForPlayer( pMember->getCharacterId(), updatePartyPacket );
      continue;
    }

    // The roster replaces the member rows. Restore their status masks in roster order.
    std::vector< FFXIVPacketBasePtr > packets{ updatePartyPacket };
    for( const auto& member : partyMembers )
    {
      packets.push_back( memberOnlineStatus( *pMember, *member ) );
    }
    server.queueForPlayer( pMember->getCharacterId(), std::move( packets ) );
  }
  return buddySlot;
}

void PartyMgr::removeParty( uint64_t partyId )
{
  m_partyIdMap.erase( partyId );
}

int8_t PartyMgr::getPartyLeaderIndex( const Party& party )
{
  size_t idx = 0;
  for( const auto& memberId : party.MemberId )
  {
    if( memberId == party.LeaderId )
      return static_cast< int8_t >( idx );
    idx++;
  }
  return -1;
}

void PartyMgr::removeMember( Party& party, const Entity::PlayerPtr& pMember )
{
  auto& ccMgr = Common::Service< World::Manager::ChatChannelMgr >::ref();
  pMember->setPartyId( 0 );
  ccMgr.removeFromChannel( party.ChatChannel, *pMember );
  party.MemberId.erase( std::remove( party.MemberId.begin(), party.MemberId.end(), pMember->getId() ),
                        party.MemberId.end() );
}
