#include "ContentFinder.h"
#include <Exd/ExdData.h>
#include <Service.h>
#include "Actor/Player.h"

#include "Network/GameConnection.h"
#include "Network/PacketWrappers/ServerNoticePacket.h"
#include "Network/PacketWrappers/UpdateFindContentPacket.h"
#include "Network/PacketWrappers/UpdateContentPacket.h"
#include "Network/PacketWrappers/NotifyFindContentPacket.h"
#include "Network/PacketWrappers/FinishContentMatchToClientPacket.h"

#include "Territory/Territory.h"
#include "Territory/InstanceContent.h"

#include "Manager/PlayerMgr.h"
#include "Manager/PartyMgr.h"
#include "Manager/TerritoryMgr.h"
#include "Manager/WarpMgr.h"

#include <WorldServer.h>
#include <algorithm>
#include <random>
#include <Util/Util.h>
#include "Network/Util/PacketUtil.h"
#include "xiv_offline/OfflineDuty.h"
#include "xiv_offline/OfflineMode.h"
#include "xiv_offline/OfflineParty.h"

using namespace Sapphire;
using namespace Sapphire::World;
using namespace Sapphire::Common;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::World::Manager;

namespace
{
  using namespace Sapphire::World;

  void reject( Entity::Player& player, uint16_t territory, const std::string& reason )
  {
    player.removeCondition( PlayerCondition::WaitingForDutyFinder );
    player.removeCondition( PlayerCondition::WaitingForDuty );
    Service< WorldServer >::ref().queueForPlayer( player.getCharacterId(),
                                                  makeUpdateFindContent( player.getId(), territory, SetResultFailed2 ) );
    if( !reason.empty() )
      Network::Util::Packet::sendChat( player, ChatType::SystemMessage, reason );
  }

  std::string checkEligibility( Entity::Player& player, const Excel::ContentFinderCondition& condition, bool undersized )
  {
    if( !player.isConnected() || !player.isLoadingComplete() || !player.isAlive() || player.isInCombat() ||
        player.isOccupiedByEvent() || player.hasCondition( PlayerCondition::BetweenAreas ) ||
        player.hasCondition( PlayerCondition::BoundByDuty ) )
      return "You cannot enter a duty right now.";
    // Offline Secure can also be requested with !frontline. Keep the retail quest flags intact.
    const bool secure = Common::isOfflineSession() && condition.InstanceContentId == 50001;
    if( !secure && !player.getDutyProgress().isUnlocked( condition.InstanceContentId ) )
      return "You have not unlocked this duty.";
    if( player.getCFPenaltyMinutes() )
      return "Your duty registration penalty has not expired.";
    if( player.getLevel() < condition.LevelMin )
      return "Your level is too low for this duty.";
    if( !undersized && player.getItemLevel() < condition.ItemLevel )
      return "Your average item level is too low for this duty.";
    if( player.getRole() == Role::None || player.getRole() == Role::Gatherer || player.getRole() == Role::Crafter )
      return "Change to a combat class or job to enter a duty.";
    return {};
  }
}

void World::ContentFinder::registerContentRequest( Entity::Player& player, uint32_t territory, uint8_t flags )
{
  registerContentsRequest( player, { territory }, flags );
}

void World::ContentFinder::registerContentsRequest( Entity::Player& player, const std::vector< uint32_t >& territories, uint8_t flags )
{
  if( isQueued( player ) )
    return;

  queueForContent( player, territories, flags );
}

void World::ContentFinder::registerRandomContentRequest( Entity::Player& player, uint32_t randomContentTypeId, uint8_t flags )
{
  auto& exd = Service< Data::ExdData >::ref();
  std::vector< uint32_t > territories;
  for( const auto& [ id, pCondition ] : exd.getRows< Excel::ContentFinderCondition >() )
  {
    const auto& condition = pCondition->data();
    if( !randomContentTypeId || condition.RandomContentType != randomContentTypeId ||
        !player.getDutyProgress().isUnlocked( condition.InstanceContentId ) )
      continue;
    auto pContent = exd.getRow< Excel::InstanceContent >( condition.InstanceContentId );
    if( !pContent )
      continue;
    auto pTerritory = exd.getRow< Excel::TerritoryType >( pContent->data().TerritoryType );
    if( pTerritory && pTerritory->data().ContentFinderConditionId == id )
      territories.push_back( pContent->data().TerritoryType );
  }
  std::shuffle( territories.begin(), territories.end(), std::mt19937{ std::random_device{}() } );
  registerContentsRequest( player, territories, flags );
}

void World::ContentFinder::queueForContent( Entity::Player& player, const std::vector< uint32_t >& territories, uint8_t flags )
{
  auto& exd = Service< Data::ExdData >::ref();
  const bool undersized = ( flags & 1 ) != 0;
  const bool offline = Common::isOfflineSession();
  std::string error = "No eligible duty was found.";
  for( const auto territory : territories )
  {
    // The wire ID is TerritoryType. Its finder row links to the InstanceContent row.
    auto pTerritory = exd.getRow< Excel::TerritoryType >( territory );
    if( !pTerritory || !pTerritory->data().ContentFinderConditionId )
      continue;
    const auto conditionId = pTerritory->data().ContentFinderConditionId;
    auto pCondition = exd.getRow< Excel::ContentFinderCondition >( conditionId );
    if( !pCondition )
      continue;
    const auto& condition = pCondition->data();
    auto pContent = exd.getRow< Excel::InstanceContent >( condition.InstanceContentId );
    auto pType = exd.getRow< Excel::ContentMemberType >( condition.ContentMemberType );
    if( !pContent || !pType || !pType->data().PartyMemberCount || pContent->data().TerritoryType != territory )
      continue;

    error = checkEligibility( player, condition, undersized );
    if( !error.empty() )
      continue;
    DutyParty party;
    if( offline )
    {
      error = OfflineDuty::selectParty( player, conditionId, undersized, party );
      if( !error.empty() )
        continue;
    }

    auto pMatch = offline || undersized ? std::make_shared< QueuedContent >( getNextRegisterId(), conditionId )
                                        : getMatchingContentList( player, conditionId ).front();
    auto pQueued = std::make_shared< QueuedPlayer >( player, pMatch->getRegisterId() );
    pMatch->m_instanceContentId = condition.InstanceContentId;
    pMatch->m_territoryType = static_cast< uint16_t >( territory );
    pMatch->m_origin = player.getTerritoryId();
    pMatch->m_flags = undersized ? FindContentFlag::Undersized : 0;
    pMatch->queuePlayer( pQueued );
    if( offline )
    {
      pMatch->m_companionSlots = party.slots;
      pMatch->m_partyMemberCount = party.size();
      pMatch->m_tankCount = party.tanks;
      pMatch->m_healerCount = party.healers;
      pMatch->m_attackerCount = party.damage;
      pMatch->m_rangeCount = 0;
    }

    m_queuedPlayer.emplace( player.getId(), pQueued );
    m_queuedContent.emplace( pMatch->getRegisterId(), pMatch );
    player.setCondition( PlayerCondition::WaitingForDutyFinder );
    if( undersized || ( offline && condition.InstanceContentId == 50001 ) ||
        pMatch->m_partyMemberCount == pType->data().PartyMemberCount )
      pMatch->setState( MatchingComplete );
    completeRegistration( player, pMatch->m_flags );
    return;
  }
  reject( player, territories.empty() ? 0 : territories.front(), error );
}

void World::ContentFinder::completeRegistration( const Entity::Player& player, uint8_t flags )
{
  auto& server = Service< WorldServer >::ref();
  auto pMatch = m_queuedContent.at( m_queuedPlayer.at( player.getId() )->getActiveRegisterId() );
  server.queueForPlayer( player.getCharacterId(), makeUpdateFindContent( player.getId(), pMatch->m_territoryType,
                                                                         CompleteRegistration, 1, static_cast< uint32_t >( player.getClass() ), flags ) );

  for( const auto& pMember : pMatch->m_players )
  {
    server.queueForPlayer( pMember->getCharacterId(), makeNotifyFindContentStatus( pMember->getEntityId(),
                                                                                   pMatch->m_territoryType, pMatch->getState() == MatchingComplete ? 2 : 1, pMatch->m_attackerCount + pMatch->m_rangeCount,
                                                                                   pMatch->m_healerCount, pMatch->m_tankCount, 0 ) );
  }
}

bool World::ContentFinder::isQueued( const Entity::Player& player ) const
{
  return m_queuedPlayer.count( player.getId() ) != 0;
}

bool World::ContentFinder::validateMatch( const QueuedContent& content )
{
  const auto pCondition = Service< Data::ExdData >::ref().getRow< Excel::ContentFinderCondition >( content.m_contentFinderId );
  if( !pCondition || content.m_players.empty() )
    return false;

  const bool undersized = ( content.m_flags & Undersized ) != 0;
  for( const auto& pQueued : content.m_players )
  {
    auto pPlayer = playerMgr().findPlayer( pQueued->getEntityId() );
    if( !pPlayer || pPlayer->getCharacterId() != pQueued->getCharacterId() ||
        static_cast< uint32_t >( pPlayer->getClass() ) != pQueued->m_classJob ||
        !checkEligibility( *pPlayer, pCondition->data(), undersized ).empty() )
      return false;
    if( Common::isOfflineSession() )
    {
      DutyParty party;
      if( pPlayer->getTerritoryId() != content.m_origin ||
          !OfflineDuty::selectParty( *pPlayer, content.m_contentFinderId, undersized, party ).empty() ||
          party.slots != content.m_companionSlots || party.tanks != content.m_tankCount ||
          party.healers != content.m_healerCount || party.size() != content.m_partyMemberCount )
        return false;
    }
  }
  return true;
}

void World::ContentFinder::update()
{
  const auto now = Common::Util::getTimeSeconds();
  auto& server = Service< WorldServer >::ref();
  for( auto it = m_queuedContent.begin(); it != m_queuedContent.end(); )
  {
    auto& content = *it->second;
    switch( content.getState() )
    {
      case MatchingComplete:
      {
        if( !validateMatch( content ) )
        {
          cancel( content, "The party changed. Please register again." );
          break;
        }
        content.m_contentPopTime = now;
        content.setState( WaitingForAccept );
        for( const auto& pQueued : content.m_players )
        {
          auto pPlayer = playerMgr().findPlayer( pQueued->getEntityId() );
          pPlayer->removeCondition( PlayerCondition::WaitingForDutyFinder );
          server.queueForPlayer( pQueued->getCharacterId(), makeFinishContentMatchToClient( pQueued->getEntityId(),
                                                                                            content.m_territoryType, pQueued->m_classJob, content.m_partyMemberCount, 0, 0, content.m_flags | OwnRequest ) );
        }
        break;
      }
      case WaitingForAccept:
        if( now >= content.m_contentPopTime + 45 )
          cancel( content, "The duty invitation expired." );
        break;
      case Accepted:
        enterInstance( content );
        break;
      default:
        break;
    }
    if( content.getState() == ToBeRemoved )
      it = m_queuedContent.erase( it );
    else
      ++it;
  }
}


void World::QueuedContent::queuePlayer( const std::shared_ptr< QueuedPlayer >& pQPlayer )
{
  m_players.push_back( pQPlayer );
  m_partyMemberCount++;
  switch( pQPlayer->getRole() )
  {
    case Role::Tank:
      m_tankCount++;
      break;
    case Role::Healer:
      m_healerCount++;
      break;
    case Role::RangedPhysical:
    case Role::RangedMagical:
      m_rangeCount++;
      break;
    case Role::Melee:
      m_attackerCount++;
      break;
    case Role::None:
    case Role::Crafter:
    case Role::Gatherer:
      break;
  }
}

bool World::QueuedContent::withdrawPlayer( const std::shared_ptr< QueuedPlayer >& pQPlayer )
{
  auto preSize = m_players.size();
  auto it = m_players.begin();
  for( ; it != m_players.end(); ++it )
  {
    if( it->get()->getCharacterId() == pQPlayer->getCharacterId() )
    {
      m_players.erase( it );
      break;
    }
  }

  auto postSize = m_players.size();
  if( preSize == postSize )
    return false;

  m_partyMemberCount--;
  switch( pQPlayer->getRole() )
  {
    case Role::Tank:
      m_tankCount--;
      break;
    case Role::Healer:
      m_healerCount--;
      break;
    case Role::RangedPhysical:
    case Role::RangedMagical:
      m_rangeCount--;
      break;
    case Role::Melee:
      m_attackerCount--;
      break;
    case Role::None:
    case Role::Crafter:
    case Role::Gatherer:
      break;
  }
  return true;
}

uint32_t World::ContentFinder::getNextRegisterId()
{
  return ++m_nextRegisterId;
}

World::ContentFinder::QueuedContentPtrList World::ContentFinder::getMatchingContentList( Entity::Player &player, uint32_t contentFinderId )
{
  QueuedContentPtrList outVec;
  for( auto& it : m_queuedContent )
  {
    auto& foundContent = it.second;
    uint32_t leftContentId = foundContent->m_contentFinderId;
    if( leftContentId != contentFinderId )
      continue;

    auto& exdData = Common::Service< Data::ExdData >::ref();
    auto content = exdData.getRow< Excel::ContentFinderCondition >( contentFinderId );
    if( !content )
      continue;

    // make sure the player has at least the required level
    if( player.getLevel() < content->data().LevelMin )
      continue;

    if( foundContent->getState() != QueuedContentState::MatchingInProgress )
      continue;

    auto contentMember = exdData.getRow< Excel::ContentMemberType >( content->data().ContentMemberType );
    if( !contentMember )
      continue;

    // skip if the party is already full
    if( foundContent->m_partyMemberCount >= contentMember->data().PartyMemberCount )
      continue;

    switch( player.getRole() )
    {
      case Role::Tank:
      {
        if( contentMember->data().TankCount <= foundContent->m_tankCount )
          continue;
        break;
      }
      case Role::Healer:
      {
        if( contentMember->data().HealerCount <= foundContent->m_healerCount )
          continue;
        break;
      }
      case Role::RangedPhysical:
      case Role::RangedMagical:
      {
        if( contentMember->data().RangeCount <= foundContent->m_rangeCount )
          continue;
        break;
      }
      case Role::Melee:
      {
        if( contentMember->data().AttackerCount <= foundContent->m_attackerCount )
          continue;
        break;
      }
      case Role::Crafter:
      case Role::Gatherer:
      case Role::None:
        continue;
    }

    outVec.push_back( foundContent );
  }

  if( outVec.empty() )
  {
    auto queuedContent = std::make_shared< QueuedContent >( getNextRegisterId(), contentFinderId );
    outVec.push_back( queuedContent );
  }
  return outVec;
}

void World::ContentFinder::accept( Entity::Player& player )
{
  auto it = m_queuedPlayer.find( player.getId() );
  if( it == m_queuedPlayer.end() || it->second->m_accepted )
    return;
  auto& queued = *it->second;
  auto pMatch = findContentByRegisterId( queued.getActiveRegisterId() );
  if( !pMatch || pMatch->getState() != WaitingForAccept || queued.getCharacterId() != player.getCharacterId() )
    return;
  if( Common::Util::getTimeSeconds() >= pMatch->m_contentPopTime + 45 )
  {
    cancel( *pMatch, "The duty invitation expired." );
    return;
  }

  queued.m_accepted = true;
  // The 3.3 client blocks Commence while WaitingForDuty is set.
  player.setCondition( PlayerCondition::WaitingForDuty );
  if( Common::isOfflineSession() )
  {
    // The local player confirms the complete party, including companions without a connection.
    pMatch->m_tankAccepted = pMatch->m_tankCount;
    pMatch->m_healerAccepted = pMatch->m_healerCount;
    pMatch->m_dpsAccepted = pMatch->m_attackerCount + pMatch->m_rangeCount;
  }
  else if( queued.getRole() == Role::Tank )
    ++pMatch->m_tankAccepted;
  else if( queued.getRole() == Role::Healer )
    ++pMatch->m_healerAccepted;
  else
    ++pMatch->m_dpsAccepted;

  for( const auto& pMember : pMatch->m_players )
  {
    Service< WorldServer >::ref().queueForPlayer( pMember->getCharacterId(), makeNotifyFindContentStatus( pMember->getEntityId(),
                                                                                                          pMatch->m_territoryType, 4, pMatch->m_dpsAccepted, pMatch->m_healerAccepted, pMatch->m_tankAccepted, 1 ) );
  }
  if( std::all_of( pMatch->m_players.begin(), pMatch->m_players.end(), []( const auto& p ) { return p->m_accepted; } ) )
    pMatch->setState( Accepted );
}

void World::ContentFinder::enterInstance( QueuedContent& content )
{
  if( !validateMatch( content ) )
  {
    cancel( content, "The party changed. Please register again." );
    return;
  }

  auto& mgr = Service< TerritoryMgr >::ref();
  auto pZone = mgr.createInstanceContent( content.m_contentFinderId );
  auto pInstance = pZone ? pZone->getAsInstanceContent() : nullptr;
  if( !pInstance )
  {
    cancel( content, "The duty could not be created." );
    return;
  }
  for( const auto& pQueued : content.m_players )
  {
    auto pPlayer = playerMgr().findPlayer( pQueued->getEntityId() );
    if( !pPlayer || !pInstance->bindPlayer( pQueued->getEntityId(), Common::isOfflineSession() ? content.m_partyMemberCount : 1 ) ||
        !OfflineParty::beginDuty( *pPlayer, content.m_companionSlots ) )
    {
      mgr.removeTerritoryInstance( pInstance->getGuId() );
      cancel( content, "The party could not enter this duty." );
      return;
    }
  }

  if( !Common::isOfflineSession() && !( content.m_flags & Undersized ) && content.m_players.size() > 1 )
  {
    std::vector< Entity::PlayerPtr > members;
    for( const auto& queued : content.m_players )
    {
      members.push_back( playerMgr().findPlayer( queued->getEntityId() ) );
    }
    Service< PartyMgr >::ref().formDutyParty( pInstance->getGuId(), members );
  }

  auto& server = Service< WorldServer >::ref();
  auto& warpMgr = Service< WarpMgr >::ref();
  const auto [ pos, rot ] = pInstance->getEntrancePosition();
  for( const auto& pQueued : content.m_players )
  {
    auto pPlayer = playerMgr().findPlayer( pQueued->getEntityId() );
    removePlayer( pPlayer->getId() );
    pPlayer->setCondition( PlayerCondition::BetweenAreas );
    server.queueForPlayer( pPlayer->getCharacterId(), makeUpdateFindContent( pPlayer->getId(), content.m_territoryType,
                                                                             SetResultReadyToEnter, 1 ) );
    server.queueForPlayer( pPlayer->getCharacterId(), makeUpdateContent( pPlayer->getId(), content.m_territoryType, 0 ) );
    warpMgr.requestMoveTerritory( *pPlayer, WarpType::WARP_TYPE_INSTANCE_CONTENT, pInstance->getGuId(), pos, rot );
  }
  content.setState( ToBeRemoved );
}

void World::ContentFinder::removePlayer( uint32_t entityId )
{
  if( auto pPlayer = playerMgr().findPlayer( entityId ) )
  {
    pPlayer->removeCondition( PlayerCondition::WaitingForDutyFinder );
    pPlayer->removeCondition( PlayerCondition::WaitingForDuty );
  }
  m_queuedPlayer.erase( entityId );
}

void World::ContentFinder::cancel( QueuedContent& content, const std::string& reason )
{
  for( const auto& pQueued : content.m_players )
  {
    if( auto pPlayer = playerMgr().findPlayer( pQueued->getEntityId() ); pPlayer && pPlayer->isConnected() )
      reject( *pPlayer, content.m_territoryType, reason );
    removePlayer( pQueued->getEntityId() );
  }
  content.setState( ToBeRemoved );
}

void World::ContentFinder::withdraw( Entity::Player& player )
{
  auto it = m_queuedPlayer.find( player.getId() );
  if( it == m_queuedPlayer.end() )
    return;
  const auto id = it->second->getActiveRegisterId();
  if( auto pMatch = findContentByRegisterId( id ) )
  {
    cancel( *pMatch, {} );
    removeContentByRegisterId( id );
  }
  else
    removePlayer( player.getId() );
}

void World::ContentFinder::onLogout( Entity::Player& player )
{
  withdraw( player );
}

std::shared_ptr< World::QueuedContent > World::ContentFinder::findContentByRegisterId( uint32_t registerId )
{
  auto it = m_queuedContent.find( registerId );
  if( it != m_queuedContent.end() )
    return it->second;
  return nullptr;
}

bool World::ContentFinder::removeContentByRegisterId( uint32_t registerId )
{
  auto it = m_queuedContent.find( registerId );
  if( it == m_queuedContent.end() )
    return false;
  m_queuedContent.erase( it );
  return true;
}

//////////////////////////////////////////////////////////////////////

uint32_t World::QueuedContent::getInstanceId() const
{
  return m_instanceContentId;
}

uint32_t World::QueuedContent::getRegisterId() const
{
  return m_registerId;
}

World::QueuedContent::QueuedContent( uint32_t registerId, uint32_t contentId ) : m_registerId( registerId ),
                                                                                 m_contentFinderId( contentId ),
                                                                                 m_state( QueuedContentState::MatchingInProgress )
{
}

uint8_t World::QueuedContent::getRoleCount( Common::Role role ) const
{
  switch( role )
  {
    case Role::Tank:
      return m_tankCount;
    case Role::Healer:
      return m_healerCount;
    case Role::RangedPhysical:
    case Role::RangedMagical:
      return m_rangeCount;
    case Role::Melee:
      return m_attackerCount;
    case Role::Crafter:
    case Role::Gatherer:
    case Role::None:
      return 0;
  }
  return 0;
}

World::QueuedContentState World::QueuedContent::getState() const
{
  return m_state;
}

void World::QueuedContent::setState( World::QueuedContentState state )
{
  m_state = state;
}

//////////////////////////////////////////////////////////////////////


World::QueuedPlayer::QueuedPlayer( const Entity::Player& player, uint32_t registerId )
{
  m_characterId = player.getCharacterId();
  m_classJob = static_cast< uint32_t >( player.getClass() );
  m_level = player.getLevel();
  m_activeRegisterId = registerId;
  m_role = player.getRole();
  m_entityId = player.getId();
}

Common::Role World::QueuedPlayer::getRole() const
{
  return m_role;
}

void World::QueuedPlayer::setActiveRegisterId( uint32_t registerId )
{
  m_activeRegisterId = registerId;
}

uint32_t World::QueuedPlayer::getActiveRegisterId() const
{
  return m_activeRegisterId;
}

uint64_t World::QueuedPlayer::getCharacterId() const
{
  return m_characterId;
}

uint32_t World::QueuedPlayer::getEntityId() const
{
  return m_entityId;
}
