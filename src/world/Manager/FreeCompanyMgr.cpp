#include <iterator>
#include "FreeCompany/FcBonuses.h"
#include <ctime>
#include <xiv_offline/LivingWorld.h>
#include <xiv_offline/OfflinePartyInternal.h>
#include <xiv_offline/OfflineMode.h>
#include <Network/Util/PacketUtil.h>
#include <Manager/TerritoryMgr.h>
#include <Territory/Territory.h>
#include <sstream>
#include <fstream>
#include <algorithm>
#include <cctype>
#include <utility>

#include <Common.h>
#include <Exd/ExdData.h>
#include <Service.h>

#include <Logging/Logger.h>
#include <Database/DatabaseDef.h>
#include <Manager/ChatChannelMgr.h>
#include <Network/GamePacket.h>

#include "FreeCompany/FreeCompany.h"
#include "FreeCompanyMgr.h"
#include "RegistrationGil.h"
#include "Notifications/SessionEvents.h"
#include "PlayerMgr.h"

#include "Actor/Player.h"

#include "WorldServer.h"

#include <Network/GameConnection.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Network/PacketWrappers/FreeCompanyResultPacket.h>
#include <Network/PacketDef/ClientIpcs.h>

#include "Session.h"

using namespace Sapphire;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::World::Manager;

namespace Sapphire::World::FcBonuses
{
  namespace
  {
    // [family][tier] -> bonus value; tier III absent (0) for Attributes, WeaknessDuration
    constexpr uint32_t g_bonusTable[ FamilyCount ][ 3 ] = {
      /* Battle          */ { 5, 10, 15 },
      /* GatheringExp    */ { 5, 10, 20 },
      /* CraftingExp     */ { 5, 10, 20 },
      /* Buddy           */ { 10, 15, 20 },
      /* WolfMarks       */ { 5, 10, 15 },
      /* Seals           */ { 5, 10, 15 },
      /* Attributes      */ { 10, 5, 0 },
      /* Gathering       */ { 5, 10, 15 },
      /* Perception      */ { 5, 10, 15 },
      /* Craftsmanship   */ { 5, 10, 15 },
      /* Control         */ { 5, 10, 15 },
      /* Spiritbond      */ { 1, 2, 3 },
      /* FoodMinutes     */ { 5, 10, 15 },
      /* GearWear        */ { 10, 20, 30 },
      /* WeaknessDuration*/ { 10, 15, 0 },
      /* Teleport        */ { 20, 30, 40 },
      /* Mgp             */ { 5, 10, 15 },
    };

    constexpr uint32_t g_tierIdBase[ 3 ] = { 1, 31, 61 };
  }

  unsigned value( const FreeCompany& fc, Family family, uint64_t now )
  {
    const auto f = static_cast< int32_t >( family );
    if( f < 0 || f >= FamilyCount )
      return 0;

    if( fc.getFcStatus() != Common::FreeCompanyStatus::Normal )
      return 0;

    const auto& actionIds = fc.getActiveActionIdArr();
    const auto& actionExpiry = fc.getActiveActionTimeLeftArr();

    unsigned best = 0;
    for( size_t i = 0; i < actionIds.size() && i < actionExpiry.size(); ++i )
    {
      const auto id = actionIds[ i ];
      if( id == 0 )
        continue;

      uint32_t tier;
      if( id >= 1 && id <= 17 )
        tier = 0;
      else if( id >= 31 && id <= 47 )
        tier = 1;
      else if( id >= 61 && id <= 77 )
        tier = 2;
      else
        continue;

      const auto idx = id - g_tierIdBase[ tier ];
      if( idx != static_cast< uint32_t >( f ) )
        continue;

      if( actionExpiry[ i ] <= now )
        continue;

      best = std::max( best, g_bonusTable[ idx ][ tier ] );
    }

    return best;
  }

  unsigned value( const Entity::Player& player, Family family )
  {
    if( !player.getCharacterId() || Common::Service< Manager::FreeCompanyMgr >::empty() )
      return 0;
    auto& fcMgr = Common::Service< Manager::FreeCompanyMgr >::ref();
    const auto pFc = fcMgr.getPlayerFreeCompany( player.getCharacterId() );
    if( !pFc )
      return 0;

    const auto amount = value( *pFc, family, static_cast< uint64_t >( std::time( nullptr ) ) );
    if( family == Attributes )
    {
      const auto job = static_cast< uint8_t >( player.getClass() );
      const auto level = player.getEffectiveLevel();
      if( !job || ( job >= 8 && job <= 18 ) || level >= ( amount == 10 ? 25 : 49 ) )
        return 0;
    }
    return amount;
  }
}

static FcAuthority rankAuthority( const Sapphire::FreeCompany& fc, uint64_t memberId )
{
  const auto rank = fc.getHierarchyType( memberId );
  if( rank == 0 )
    return FcMasterAuthority;

  FcAuthority authority{};
  const auto& permissions = fc.ranks().rows[ rank ].permissions;
  static_assert( sizeof( authority.bytes ) == sizeof( permissions ) );
  std::memcpy( authority.bytes, permissions.data(), sizeof( permissions ) );
  return authority;
}

bool FreeCompanyMgr::loadFreeCompanies()
{
  auto& chatChannelMgr = Common::Service< Manager::ChatChannelMgr >::ref();

  auto fcList = dbSelectFcsAll();

  for( const auto& fcPtr : fcList )
  {
    if( m_maxFcId < fcPtr->getId() )
      m_maxFcId = fcPtr->getId();

    auto chatChannelId = chatChannelMgr.createChatChannel( Common::ChatChannelType::FreeCompanyChat );
    fcPtr->setChatChannel( chatChannelId );
    m_fcIdMap[ fcPtr->getId() ] = fcPtr;
    m_fcNameMap[ fcPtr->getName() ] = fcPtr;

    auto members = dbSelectMembersByFc( fcPtr->getId() );
    for( const auto& member : members )
    {
      fcPtr->addMember( member.characterId, member.hierarchyId, member.lastLogout );
      fcPtr->getMemberDetails( member.characterId )->memo = member.memo;
      m_charaIdToFcIdMap[ member.characterId ] = fcPtr->getId();
    }
  }

  return true;
}

void FreeCompanyMgr::writeFreeCompany( uint64_t fcId )
{
  auto fc = getFreeCompanyById( fcId );

  if( !fc )
  {
    Logger::error( "FreeCompanyMgr: FreeCompany {} not found for write!", fcId );
    return;
  }

  dbUpdateFc( *fc );
}

namespace
{
  std::string toLower( std::string str )
  {
    std::transform( str.begin(), str.end(), str.begin(),
                     []( unsigned char c ) { return static_cast< char >( std::tolower( c ) ); } );
    return str;
  }
}

FreeCompanyPtr FreeCompanyMgr::getFreeCompanyByName( const std::string& name )
{
  const auto lowerName = toLower( name );
  for( const auto& entry : m_fcNameMap )
  {
    if( toLower( entry.first ) == lowerName )
      return entry.second;
  }
  return nullptr;
}

FreeCompanyPtr FreeCompanyMgr::getFreeCompanyById( uint64_t fcId )
{
  auto it = m_fcIdMap.find( fcId );
  if( it == m_fcIdMap.end() )
    return nullptr;
  else
    return it->second;
}

static bool runTransaction( Db::DbWorkerPool< Db::ZoneDbConnection >& db, const Db::TransactionWork& work )
{
  try
  {
    db.transaction( work );
    return true;
  }
  catch( const Mysql::Error& )
  {
    return false;
  }
}

static void memberInsert( Db::Transaction& tx, uint64_t fcId, uint64_t characterId, uint8_t hierarchyId )
{
  /*! FreeCompanyId, FcMemberId, HierarchyType, LastLogout */
  tx.execute( Db::ZoneDbStatements::FC_MEMBERS_INS,
              fcId,
              characterId,
              static_cast< uint32_t >( hierarchyId ),
              static_cast< uint32_t >( 0 ) );
}

//////////////////////////////////////////////////////////////////////////////////////////////////////
/// DB Related functions
//////////////////////////////////////////////////////////////////////////////////////////////////////


static void companyInsert( Db::Transaction& tx, const Sapphire::FreeCompany& fc )
{
  //FreeCompanyId, MasterCharacterId, FcName, FcTag, FcCredit, FcCreditAccumu, FcRank, FcPoint,
  //ReputationList, CrestId, CreateDate, GrandCompanyID, FcStatus, FcBoard, FcMotto
  std::vector< uint8_t > rep( 24 );
  tx.execute( Db::ZoneDbStatements::FC_INS,
              fc.getId(),
              fc.getMasterId(),
              fc.getName(),
              fc.getTag(),
              static_cast< uint64_t >( 0 ),
              static_cast< uint64_t >( 0 ),
              static_cast< uint32_t >( 1 ),
              static_cast< uint64_t >( 0 ),
              rep,
              static_cast< uint64_t >( 0 ),
              static_cast< uint32_t >( Common::Util::getTimeSeconds() ),
              static_cast< uint32_t >( fc.getGrandCompany() ),
              static_cast< uint32_t >( static_cast< uint8_t >( Common::FreeCompanyStatus::InviteStart ) ),
              std::string( "" ),
              std::string( "" ),
              fc.getRosterOwnerId() );
}



static void statusUpdate( Db::Transaction& tx, uint64_t id, Common::FreeCompanyStatus status,
                          std::optional< uint32_t > remainingGil = std::nullopt )
{
  // ( FcStatus, HasRemainingGil, RemainingGil, FreeCompanyId )
  tx.execute( Db::ZoneDbStatements::FC_STATUS,
              static_cast< uint32_t >( status ),
              static_cast< uint32_t >( remainingGil.has_value() ),
              static_cast< uint32_t >( remainingGil.value_or( 0 ) ),
              id );
}

bool FreeCompanyMgr::addMember( uint64_t fcId, uint64_t memberId )
{
  auto pFc = getFreeCompanyById( fcId );
  if( !pFc )
    return false;

  // master = 0, all other members = 2
  const uint8_t hierarchyId = ( pFc->getMasterId() == memberId ) ? 0 : 2;

  if( !memberId || getPlayerFreeCompany( memberId ) )
    return false;
  const bool inviteComplete = pFc->getFcStatus() == Common::FreeCompanyStatus::InviteStart &&
                              pFc->getMemberIdList().size() == 3;

  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  if( !runTransaction( db, [ & ]( Db::Transaction& tx )
  {
    memberInsert( tx, fcId, memberId, hierarchyId );
    if( inviteComplete )
      statusUpdate( tx, fcId, Common::FreeCompanyStatus::InviteComplete );
  } ) )
    return false;

  if( inviteComplete )
    pFc->setFcStatus( Common::FreeCompanyStatus::InviteComplete );
  m_pendingInvites.erase( memberId );
  if( inviteComplete )
    purgeInvitesForFc( fcId );
  m_charaIdToFcIdMap[ memberId ] = fcId;
  pFc->addMember( memberId, hierarchyId, 0 );
  return true;
}

bool FreeCompanyMgr::validCompanyText( const std::string& name, const std::string& tag )
{
  auto safeText = []( const std::string& text, std::size_t minLen, std::size_t maxLen ) -> bool
  {
    if( text.size() < minLen || text.size() > maxLen )
      return false;
    for( char c : text )
    {
      const auto uc = static_cast< unsigned char >( c );
      // letters, numbers, and a small safe subset only; rejects control chars and delimiters
      if( std::isalnum( uc ) || c == ' ' || c == '\'' || c == '-' || c == '.' )
        continue;
      return false;
    }
    return true;
  };
  return safeText( name, 3, 20 ) && safeText( tag, 1, 5 ) &&
         name.front() != ' ' && name.back() != ' ' && tag.find( ' ' ) == std::string::npos;
}

bool FreeCompanyMgr::validatePetition( const std::string& name, const std::string& tag, Entity::Player& founder )
{
  if( !validCompanyText( name, tag ) || getPlayerFreeCompany( founder.getCharacterId() ) )
    return false;

  if( founder.getLevel() < 25 )
    return false;

  const auto gc = founder.getGc();
  if( gc < 1 || gc > 3 )
    return false;

  if( getFreeCompanyByName( name ) || World::LivingWorld::reservedCompanyName( name ) )
    return false;

  return true;
}

FreeCompanyPtr FreeCompanyMgr::createFreeCompany( const std::string& name, const std::string& tag, Entity::Player& player )
{
  if( !validatePetition( name, tag, player ) )
    return nullptr;

  uint64_t freeCompanyId = ++m_maxFcId;

  auto& chatChannelMgr = Common::Service< Manager::ChatChannelMgr >::ref();
  auto chatChannelId = chatChannelMgr.createChatChannel( Common::ChatChannelType::FreeCompanyChat );


  uint64_t masterId = player.getCharacterId();


  uint32_t createDate = Common::Util::getTimeSeconds();

  auto fcPtr = std::make_shared< FreeCompany >( freeCompanyId, name, tag, masterId, chatChannelId );
  fcPtr->setCreateDate( createDate );
  fcPtr->setGrandCompany( player.getGc() );
  fcPtr->setFcStatus( Common::FreeCompanyStatus::InviteStart );
  fcPtr->setRank( 1 );
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  if( !runTransaction( db, [ & ]( Db::Transaction& tx )
  {
    companyInsert( tx, *fcPtr );
    memberInsert( tx, freeCompanyId, masterId, 0 );
  } ) )
    return nullptr;
  m_charaIdToFcIdMap[ masterId ] = freeCompanyId;
  m_fcIdMap[ freeCompanyId ] = fcPtr;
  m_fcNameMap[ name ] = fcPtr;

  fcPtr->addMember( masterId, 0, createDate );

  auto& server = Common::Service< World::WorldServer >::ref();

  auto fcResult = makeFcResult( player, freeCompanyId,
                                2, FreeCompanyResultPacket::ResultType::Create,
                                0, FreeCompanyResultPacket::UpdateStatus::Execute,
                                fcPtr->getName(), fcPtr->getTag() );

  server.queueForPlayer( player.getCharacterId(), fcResult );

  sendFcStatus( player );
  return fcPtr;
}

void FreeCompanyMgr::sendFreeCompanyStatus( Entity::Player& player )
{
  auto& server = Common::Service< World::WorldServer >::ref();

  auto fcStatusResult = makeZonePacket< FFXIVIpcGetFcStatusResult >( player.getId() );

  auto playerFc = getPlayerFreeCompany( player.getCharacterId() );
  if( !playerFc )
    return;

  fcStatusResult->data().HierarchyType = playerFc->getHierarchyType( player.getCharacterId() );
  fcStatusResult->data().AuthorityList = playerFc->getFcStatus() == Common::FreeCompanyStatus::Normal ? rankAuthority( *playerFc, player.getCharacterId() ) : FcAuthority{};
  fcStatusResult->data().ChannelID = playerFc->getChatChannel();
  fcStatusResult->data().Param = 2; // this appears to control which packets are requested afterwards
  fcStatusResult->data().CharaFcParam = 0;
  fcStatusResult->data().CrestID = playerFc->getCrest();
  fcStatusResult->data().FcRank = playerFc->getRank();
  fcStatusResult->data().IsFcAction = playerFc->getRank() >= 5 && playerFc->getFcStatus() == Common::FreeCompanyStatus::Normal;
  fcStatusResult->data().FcStatus = static_cast< uint8_t >( playerFc->getFcStatus() );
  fcStatusResult->data().FreeCompanyID = playerFc->getId();
  fcStatusResult->data().GrandCompanyID = playerFc->getGrandCompany();

  server.queueForPlayer( player.getCharacterId(), fcStatusResult );

}

FreeCompanyPtr FreeCompanyMgr::getPlayerFreeCompany( uint64_t characterId )
{
  auto it = m_charaIdToFcIdMap.find( characterId );
  if( it != m_charaIdToFcIdMap.end() )
    return getFreeCompanyById( it->second );

  return nullptr;
}

void FreeCompanyMgr::sendFcInviteList( Entity::Player& player )
{
  auto& playerMgr = Common::Service< World::Manager::PlayerMgr >::ref();
  auto fc = getPlayerFreeCompany( player.getCharacterId() );
  if( !fc )
    return;

  auto& server = Common::Service< World::WorldServer >::ref();

  auto inviteListPacket = makeZonePacket< FFXIVIpcGetFcInviteListResult >( player.getId() );
  inviteListPacket->data().GrandCompanyID = fc->getGrandCompany();
  inviteListPacket->data().FreeCompanyID = fc->getId();
  auto& data = inviteListPacket->data();
  data.CreateDate = fc->getCreateDate();
  fc->getTag().copy( data.FcTag, sizeof( data.FcTag ) - 1 );
  fc->getName().copy( data.FreeCompanyName, sizeof( data.FreeCompanyName ) - 1 );

  // fill master character data, offline master still resolves via saved names
  if( auto masterCharacter = playerMgr.findPlayer( fc->getMasterId() ) )
  {
    inviteListPacket->data().MasterCharacter.GrandCompanyID = masterCharacter->getGc();
    inviteListPacket->data().MasterCharacter.CharacterID = masterCharacter->getCharacterId();
    strcpy( inviteListPacket->data().MasterCharacter.CharacterName, masterCharacter->getName().c_str() );
    inviteListPacket->data().MasterCharacter.SelectRegion = masterCharacter->getSearchSelectRegion();
    inviteListPacket->data().MasterCharacter.OnlineStatus = static_cast< uint64_t >( masterCharacter->getOnlineStatus() );
    inviteListPacket->data().MasterCharacter.GrandCompanyRank[ 0 ] = masterCharacter->getGcRankArray()[ 0 ];
    inviteListPacket->data().MasterCharacter.GrandCompanyRank[ 1 ] = masterCharacter->getGcRankArray()[ 1 ];
    inviteListPacket->data().MasterCharacter.GrandCompanyRank[ 2 ] = masterCharacter->getGcRankArray()[ 2 ];
  }
  else
  {
    inviteListPacket->data().MasterCharacter.CharacterID = fc->getMasterId();
    memberName( *fc, fc->getMasterId() ).copy( data.MasterCharacter.CharacterName, sizeof( data.MasterCharacter.CharacterName ) - 1 );
  }

  // up to three persisted petition signatures, dismissed or offline included
  uint8_t idx = 0;
  for( auto entry : fc->getMemberIdList() )
  {
    if( entry == 0 || entry == fc->getMasterId() )
      continue;

    if( idx >= sizeof( inviteListPacket->data().InviteCharacter ) / sizeof( inviteListPacket->data().InviteCharacter[ 0 ] ) )
      break;

    auto& signee = inviteListPacket->data().InviteCharacter[ idx++ ];
    signee.CharacterID = entry;
    memberName( *fc, entry ).copy( signee.CharacterName, sizeof( signee.CharacterName ) - 1 );
    if( auto signeePlayer = playerMgr.findPlayer( entry ) )
    {
      signee.SelectRegion = signeePlayer->getSearchSelectRegion();
      signee.OnlineStatus = static_cast< uint64_t >( signeePlayer->getOnlineStatus() );
    }
  }

  server.queueForPlayer( player.getCharacterId(), inviteListPacket );
}

void FreeCompanyMgr::sendFcStatus( Entity::Player& player )
{
  auto fc = getPlayerFreeCompany( player.getCharacterId() );
  auto fcResultPacket = makeZonePacket< FFXIVIpcGetFcStatusResult >( player.getId() );
  auto& resultData = fcResultPacket->data();
  resultData.CharaFcParam = 1;

  if( fc )
  {
    resultData.FreeCompanyID = fc->getId();
    resultData.AuthorityList = fc->getFcStatus() == Common::FreeCompanyStatus::Normal ?
                               rankAuthority( *fc, player.getCharacterId() ) : FcAuthority{};
    resultData.HierarchyType = fc->getHierarchyType( player.getCharacterId() );
    resultData.GrandCompanyID = fc->getGrandCompany();
    resultData.FcRank = fc->getRank();
    resultData.IsFcAction = fc->getRank() >= 5 && fc->getFcStatus() == Common::FreeCompanyStatus::Normal;
    resultData.CrestID = fc->getCrest();
    resultData.FcStatus = static_cast< uint8_t >( fc->getFcStatus() );
    resultData.ChannelID = fc->getChatChannel();
    //resultData.CharaFcParam = 1;
    //resultData.CharaFcState = 1;
  }

  auto& server = Common::Service< World::WorldServer >::ref();
  server.queueForPlayer( player.getCharacterId(), fcResultPacket );
}

void FreeCompanyMgr::onFcLogin( const Notifications::PlayerLoggedIn& event )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto& player = event.player;
  const auto characterId = player.getCharacterId();

  auto fc = getPlayerFreeCompany( characterId );
  if( !fc )
    return;

  if( fc->getFcStatus() != Common::FreeCompanyStatus::Normal )
  {
    sendFcStatus( player );
    sendFcInviteList( player );
    return;
  }
  Common::Service< ChatChannelMgr >::ref().addToChannel( fc->getChatChannel(), player );
  if( !m_onlineSessions.insert( &event.session ).second )
    return;

  auto fcResultSelf = makeFcResult( player, fc->getId(), m_onlineSessions.size(),
                                    FreeCompanyResultPacket::ResultType::FcLogin,
                                    0, FreeCompanyResultPacket::UpdateStatus::Execute,
                                    fc->getName(), fc->getTag() );

  server.queueForPlayer( characterId, fcResultSelf );

  auto fcResultOthers = makeFcResult( player, fc->getId(), m_onlineSessions.size(),
                                      FreeCompanyResultPacket::ResultType::FcLogin,
                                      0, FreeCompanyResultPacket::UpdateStatus::Member,
                                      fc->getName(), player.getName() );

  server.queueForFreeCompany( fc->getId(), fcResultOthers, { characterId } );
}

static void recordLogout( Sapphire::FreeCompany& fc, uint64_t memberId )
{
  if( auto* member = fc.getMemberDetails( memberId ) )
  {
    const auto now = Common::Util::getTimeSeconds();

    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

    /*! HierarchyType, LastLogout, FcMemo, FcMemberId, FreeCompanyId */
    if( runTransaction( db, [ & ]( Db::Transaction& tx )
    {
      tx.execute( Db::ZoneDbStatements::FC_MEMBERS_UP,
                  static_cast< uint32_t >( member->hierarchyId ),
                  static_cast< uint32_t >( now ),
                  member->memo,
                  memberId,
                  fc.getId() );
    } ) )
      member->lastLogout = now;
  }
}

void FreeCompanyMgr::noteCompanionLogout( const Entity::Player& owner, uint32_t actorEntityId )
{
  auto fc = companionCompany( owner, actorEntityId );
  if( !fc )
    return;

  const auto slot = static_cast< std::ptrdiff_t >( actorEntityId ) - World::OfflinePartyDetail::FIRST_COMPANION_ID;
  recordLogout( *fc, companionId( fc->getId(), slot ) );
}

void FreeCompanyMgr::onFcLogout( const Notifications::PlayerLoggedOut& event )
{
  m_onlineSessions.erase( &event.session );
  m_pendingInvites.erase( event.player.getCharacterId() );
  purgeInvitesByMaster( event.player.getCharacterId() );

  auto& server = Common::Service< World::WorldServer >::ref();
  auto& player = event.player;
  const auto characterId = player.getCharacterId();

  auto fc = getPlayerFreeCompany( characterId );
  if( !fc )
    return;

  recordLogout( *fc, characterId );
  auto fcResultOthers = makeFcResult( player, fc->getId(), m_onlineSessions.size(),
                                      FreeCompanyResultPacket::ResultType::FcLogout,
                                      0, FreeCompanyResultPacket::UpdateStatus::Member,
                                      fc->getName(), player.getName() );

  server.queueForFreeCompany( fc->getId(), fcResultOthers, { characterId } );
}

void FreeCompanyMgr::purgeInvitesForFc( uint64_t fcId )
{
  for( auto it = m_pendingInvites.begin(); it != m_pendingInvites.end(); )
  {
    if( it->second.fcId == fcId )
      it = m_pendingInvites.erase( it );
    else
      ++it;
  }
}

void FreeCompanyMgr::purgeInvitesByMaster( uint64_t masterId )
{
  for( auto it = m_pendingInvites.begin(); it != m_pendingInvites.end(); )
  {
    if( it->second.masterId == masterId )
      it = m_pendingInvites.erase( it );
    else
      ++it;
  }
}

void FreeCompanyMgr::refreshMembers( FreeCompany& fc )
{
  auto& playerMgr = Common::Service< PlayerMgr >::ref();
  auto& chatChannelMgr = Common::Service< ChatChannelMgr >::ref();

  // if the FC is no longer registered, this is a disband refresh:
  // everyone left in the member list is a former member
  const bool disband = m_fcIdMap.find( fc.getId() ) == m_fcIdMap.end();

  for( auto id : fc.getMemberIdList() )
  {
    auto member = playerMgr.findPlayer( id );
    if( !member )
      continue;

    sendFcStatus( *member );
    if( disband )
    {
      chatChannelMgr.removeFromChannel( fc.getChatChannel(), *member );
      continue;
    }

    if( fc.getFcStatus() == Common::FreeCompanyStatus::Normal )
      chatChannelMgr.addToChannel( fc.getChatChannel(), *member );
    else
      sendFcInviteList( *member );
  }
}

bool FreeCompanyMgr::sign( Entity::Player& founder, uint64_t signerId, const std::string& signerName )
{
  auto& server = Common::Service< World::WorldServer >::ref();

  auto fc = getPlayerFreeCompany( founder.getCharacterId() );
  if( !fc || fc->getMasterId() != founder.getCharacterId() )
    return false;

  // pending petitions only
  if( fc->getFcStatus() != Common::FreeCompanyStatus::InviteStart )
    return false;

  // founder may not sign their own petition
  if( signerId == fc->getMasterId() )
    return false;

  const auto& members = fc->getMemberIdList();

  // distinct signers only
  if( members.find( signerId ) != members.end() )
    return false;

  // founder + max 3 signers
  if( members.size() >= 4 )
    return false;

  if( !addMember( fc->getId(), signerId ) )
    return false;

  auto fcResultSelf = makeFcResult( founder, fc->getId(), m_onlineSessions.size(),
                                    FreeCompanyResultPacket::ResultType::FcCreateAccept,
                                    0, FreeCompanyResultPacket::UpdateStatus::Execute,
                                    fc->getName(), fc->getTag() );

  server.queueForPlayer( founder.getCharacterId(), fcResultSelf );

  auto fcResultOthers = makeFcResult( founder, fc->getId(), m_onlineSessions.size(),
                                      FreeCompanyResultPacket::ResultType::FcCreateAccept,
                                      0, FreeCompanyResultPacket::UpdateStatus::Member,
                                      fc->getName(), signerName );

  server.queueForFreeCompany( fc->getId(), fcResultOthers, { founder.getCharacterId() } );

  refreshMembers( *fc );
  return true;
}

bool FreeCompanyMgr::submit( Entity::Player& founder )
{
  auto& server = Common::Service< World::WorldServer >::ref();

  auto fc = getPlayerFreeCompany( founder.getCharacterId() );
  if( !fc || fc->getMasterId() != founder.getCharacterId() || fc->getMemberIdList().size() != 4 )
    return false;

  // InviteComplete gate ensures the 15000 gil fee is charged exactly once
  if( fc->getFcStatus() != Common::FreeCompanyStatus::InviteComplete )
    return false;

  if( founder.getLevel() < 25 )
    return false;

  const auto gc = founder.getGc();
  if( gc < 1 || gc > 3 )
    return false;

  if( founder.getCurrency( Common::CurrencyType::Gil ) < 15000 )
    return false;

  const auto remainingGil = founder.getCurrency( Common::CurrencyType::Gil ) - 15000;
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  if( !runTransaction( db, [ & ]( Db::Transaction& tx )
  {
    statusUpdate( tx, fc->getId(), Common::FreeCompanyStatus::Normal, remainingGil );
  } ) )
    return false;
  syncRegistrationGil( founder, remainingGil );
  fc->setFcStatus( Common::FreeCompanyStatus::Normal );
  refreshMembers( *fc );

  auto fcResult = makeFcResult( founder, fc->getId(), m_onlineSessions.size(),
                                FreeCompanyResultPacket::ResultType::CreateComplete,
                                0, FreeCompanyResultPacket::UpdateStatus::Execute,
                                fc->getName(), fc->getTag() );

  server.queueForPlayer( founder.getCharacterId(), fcResult );

  return true;
}


bool FreeCompanyMgr::requestInvite( Entity::Player& master, Entity::Player& target, bool petition )
{
  const auto pFc = getPlayerFreeCompany( master.getCharacterId() );
  if( !pFc )
    return false;

  if( pFc->getMasterId() != master.getCharacterId() )
    return false;

  const auto state = pFc->getFcStatus();
  const auto requiredState = petition ? Common::FreeCompanyStatus::InviteStart
                                      : Common::FreeCompanyStatus::Normal;
  if( state != requiredState )
    return false;

  if( getPlayerFreeCompany( target.getCharacterId() ) )
    return false;

  const auto now = Common::Util::getTimeSeconds();
  const auto targetId = target.getCharacterId();

  // idempotence: never overwrite another unexpired invite
  if( auto it = m_pendingInvites.find( targetId ); it != m_pendingInvites.end() )
  {
    if( it->second.expiry > now )
    {
      if( it->second.masterId == master.getCharacterId() &&
          it->second.fcId == pFc->getId() &&
          it->second.petition == petition )
        return true; // identical invite already pending

      return false; // someone else's unexpired invite, do not clobber
    }
    m_pendingInvites.erase( it );
  }

  PendingInvite invite;
  invite.masterId = master.getCharacterId();
  invite.fcId = pFc->getId();
  invite.petition = petition;
  invite.expiry = now + 300;

  m_pendingInvites[ targetId ] = invite;
  return true;
}

bool FreeCompanyMgr::answerInvite( Entity::Player& master, Entity::Player& target, bool petition, bool accept )
{
  const auto itInvite = m_pendingInvites.find( target.getCharacterId() );
  if( itInvite == m_pendingInvites.end() )
    return false;

  const auto& invite = itInvite->second;

  // only the correct (master, target, petition) tuple may consume the invite
  if( invite.masterId != master.getCharacterId() || invite.petition != petition )
    return false;

  // expired: consume and fail
  if( Common::Util::getTimeSeconds() >= invite.expiry )
  {
    m_pendingInvites.erase( itInvite );
    return false;
  }

  const auto pFc = getFreeCompanyById( invite.fcId );
  if( !pFc )
    return false;

  if( pFc->getMasterId() != master.getCharacterId() )
    return false;

  const auto state = pFc->getFcStatus();
  const auto requiredState = petition ? Common::FreeCompanyStatus::InviteStart
                                      : Common::FreeCompanyStatus::Normal;
  if( state != requiredState )
    return false;

  m_pendingInvites.erase( itInvite );

  if( !accept )
    return true;

  return petition
    ? sign( master, target.getCharacterId(), target.getName() )
    : recruit( master, target.getCharacterId(), target.getName() );
}



uint64_t FreeCompanyMgr::companionId( uint64_t fcId, size_t zeroBasedSlot )
{
  return 0x7ffc000000000000ULL | ( fcId << 3 ) | zeroBasedSlot;
}

std::string FreeCompanyMgr::memberName( const FreeCompany& fc, uint64_t memberId )
{
  // companion ids: 0x7ffc | fcId(32) | slot(3)
  if( ( memberId & 0xffff000000000000ULL ) == 0x7ffc000000000000ULL )
  {
    const auto slot = static_cast< size_t >( memberId & 0x7ULL );
    const auto rosterOwnerId = fc.getRosterOwnerId();
    if( !rosterOwnerId || !fc.getMemberIdList().count( rosterOwnerId ) ||
        companionId( fc.getId(), slot ) != memberId || !fc.getMemberIdList().count( memberId ) )
      return {};
    std::ifstream file( World::OfflinePartyDetail::partyFolder + std::to_string( rosterOwnerId ) + ".party" );
    if( !file )
      return {};

    const auto lineup = Common::OfflineRoster::read( file );
    if( slot >= lineup.size() )
      return {};

    return lineup[ slot ].name;
  }

  auto& playerMgr = Common::Service< World::Manager::PlayerMgr >::ref();
  if( auto player = playerMgr.findPlayer( memberId ) )
    return player->getName();

  return playerMgr.getPlayerNameFromDb( memberId, true );
}

bool FreeCompanyMgr::inviteCompanion( Entity::Player& owner, const std::string& name, bool petition )
{
  const auto it = World::OfflinePartyDetail::rosters.find( owner.getCharacterId() );
  if( it == World::OfflinePartyDetail::rosters.end() )
    return false;

  auto& roster = it->second;
  auto pOwner = roster.pOwner.lock();
  if( !pOwner || pOwner.get() != &owner )
    return false;

  if( roster.party == 0 || roster.party != owner.getPartyId() )
    return false;

  if( roster.guestsActive || roster.inDuty )
    return false;

  for( size_t slot = 0; slot < roster.companions.size(); ++slot )
  {
    auto& companion = roster.companions[ slot ];
    if( !companion.visible || companion.departureUntil != 0 )
      continue;

    if( !companion.pActor || companion.pActor->getPartyId() != roster.party || companion.pActor->getName() != name )
      continue;

    if( companion.pActor->getTerritoryId() != owner.getTerritoryId() )
      continue;

    auto fc = getPlayerFreeCompany( owner.getCharacterId() );
    if( !fc || fc->getMasterId() != owner.getCharacterId() || fc->getRosterOwnerId() != owner.getCharacterId() )
      return false;

    const auto id = companionId( fc->getId(), slot );
    return petition ? sign( owner, id, name ) : recruit( owner, id, name );
  }
  return false;
}

FreeCompanyPtr FreeCompanyMgr::companionCompany( const Entity::Player& owner, uint32_t entityId )
{
  const auto it = World::OfflinePartyDetail::rosters.find( owner.getCharacterId() );
  if( it == World::OfflinePartyDetail::rosters.end() )
    return {};

  auto& roster = it->second;
  auto pOwner = roster.pOwner.lock();
  if( !pOwner || pOwner.get() != &owner )
    return {};

  if( roster.guestsActive )
    return {};
  const auto slot = static_cast< std::ptrdiff_t >( entityId ) - World::OfflinePartyDetail::FIRST_COMPANION_ID;
  if( slot < 0 || static_cast< std::size_t >( slot ) >= roster.companions.size() )
    return {};

  auto& companion = roster.companions[ slot ];
  if( !companion.pActor || companion.pActor->getId() != entityId )
    return {};

  // visible is false during spawn, so it is intentionally not checked here
  auto fc = getPlayerFreeCompany( owner.getCharacterId() );
  if( !fc || !fc->getRosterOwnerId() || fc->getRosterOwnerId() != owner.getCharacterId() ||
      !fc->getMemberIdList().count( owner.getCharacterId() ) || fc->getFcStatus() != Common::FreeCompanyStatus::Normal )
    return {};

  if( !fc->getMemberIdList().count( companionId( fc->getId(), slot ) ) )
    return {};

  return fc;
}

Entity::PlayerPtr FreeCompanyMgr::activeCompanion( Entity::Player& viewer, const FreeCompany& fc, uint64_t memberId )
{
  const auto it = World::OfflinePartyDetail::rosters.find( viewer.getCharacterId() );
  if( it == World::OfflinePartyDetail::rosters.end() )
    return {};

  auto& roster = it->second;
  auto pOwner = roster.pOwner.lock();
  if( !pOwner || pOwner.get() != &viewer )
    return {};

  if( roster.guestsActive || !roster.party || roster.party != viewer.getPartyId() )
    return {};

  auto pFc = getPlayerFreeCompany( viewer.getCharacterId() );
  if( !pFc || pFc.get() != &fc )
    return {};

  if( !fc.getRosterOwnerId() || fc.getRosterOwnerId() != viewer.getCharacterId() ||
      !fc.getMemberIdList().count( viewer.getCharacterId() ) || fc.getFcStatus() != Common::FreeCompanyStatus::Normal )
    return {};

  if( !fc.getMemberIdList().count( memberId ) )
    return {};

  for( size_t slot = 0; slot < roster.companions.size(); ++slot )
  {
    if( companionId( fc.getId(), slot ) != memberId )
      continue;

    auto& companion = roster.companions[ slot ];
    if( companion.departureUntil || !companion.pActor || companion.pActor->getPartyId() != roster.party ||
        companion.pActor->getId() != World::OfflinePartyDetail::FIRST_COMPANION_ID + slot )
      return {};

    // visible is false during spawn, so it is intentionally not checked here
    return companion.pActor;
  }
  return {};
}

uint16_t FreeCompanyMgr::onlineMemberCount( Entity::Player& viewer, const FreeCompany& fc )
{
  uint16_t online = 0;
  for( auto memberId : fc.getMemberIdList() )
  {
    if( activeCompanion( viewer, fc, memberId ) )
      ++online;
    else if( auto pMember = Common::Service< PlayerMgr >::ref().findPlayer( memberId ) )
    {
      if( pMember->isConnected() )
        ++online;
    }
  }
  return online;
}

bool FreeCompanyMgr::disband( Entity::Player& master )
{
  auto pFc = getPlayerFreeCompany( master.getCharacterId() );
  if( !pFc )
    return false;

  // only the master may disband
  if( pFc->getMasterId() != master.getCharacterId() )
    return false;

  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

  if( !runTransaction( db, [ & ]( Db::Transaction& tx )
  {
    tx.execute( Db::ZoneDbStatements::FC_CLEAR_MEMBERS, pFc->getId() );
    tx.execute( Db::ZoneDbStatements::FC_DEL, pFc->getId() );
  } ) )
    return false;

  for( const auto& member : pFc->getMemberIdList() )
    m_charaIdToFcIdMap.erase( member );

  m_fcNameMap.erase( pFc->getName() );
  purgeInvitesForFc( pFc->getId() );
  m_fcIdMap.erase( pFc->getId() );

  refreshMembers( *pFc );

  return true;
}

bool FreeCompanyMgr::remove( Entity::Player& actor, uint64_t memberId )
{
  auto pFc = getPlayerFreeCompany( actor.getCharacterId() );
  if( !pFc )
    return false;

  const bool self = actor.getCharacterId() == memberId;
  const bool isMaster = pFc->getMasterId() == actor.getCharacterId();

  // removal of self is allowed for everyone except the master,
  // removal of others is only allowed by the master
  if( self && isMaster )
    return false;
  if( ( !self && !isMaster ) || !pFc->getMemberIdList().count( memberId ) )
    return false;

  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

  const bool reopen = pFc->getFcStatus() == Common::FreeCompanyStatus::InviteComplete;
  if( !runTransaction( db, [ & ]( Db::Transaction& tx )
  {
    tx.execute( Db::ZoneDbStatements::FC_MEMBERS_DEL, memberId );
    if( reopen )
      statusUpdate( tx, pFc->getId(), Common::FreeCompanyStatus::InviteStart );
  } ) )
    return false;
  if( reopen )
    pFc->setFcStatus( Common::FreeCompanyStatus::InviteStart );
  pFc->removeMember( memberId );
  m_charaIdToFcIdMap.erase( memberId );
  if( auto member = Common::Service< PlayerMgr >::ref().findPlayer( memberId ) )
  {
    Common::Service< ChatChannelMgr >::ref().removeFromChannel( pFc->getChatChannel(), *member );
    sendFcStatus( *member );
  }

  refreshMembers( *pFc );

  return true;
}

bool FreeCompanyMgr::renameFreeCompany( uint64_t fcId, const std::string& name, const std::string& tag, Entity::Player& player )
{
  auto pFc = getFreeCompanyById( fcId );
  if( !pFc )
    return false;

  // owner only
  if( pFc->getMasterId() != player.getCharacterId() )
    return false;

  if( !validCompanyText( name, tag ) )
    return false;

  if( World::LivingWorld::reservedCompanyName( name ) )
    return false;

  // name must not collide with another FC (case insensitive)
  auto pExisting = getFreeCompanyByName( name );
  if( pExisting && pExisting->getId() != fcId )
    return false;

  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  if( !runTransaction( db, [ & ]( Db::Transaction& tx )
  {
    tx.execute( Db::FC_RENAME, name, tag, fcId );
  } ) )
    return false;

  m_fcNameMap.erase( pFc->getName() );
  pFc->setName( name );
  pFc->setTag( tag );
  m_fcNameMap[ name ] = pFc;

  refreshMembers( *pFc );
  return true;
}

bool FreeCompanyMgr::recruit( Entity::Player& master, uint64_t id, const std::string& name )
{
  auto pFc = getPlayerFreeCompany( master.getCharacterId() );
  if( !pFc || pFc->getMasterId() != master.getCharacterId() )
    return false;

  // target must not already be in a free company
  if( getPlayerFreeCompany( id ) )
    return false;

  if( pFc->getFcStatus() != Common::FreeCompanyStatus::Normal || !addMember( pFc->getId(), id ) )
    return false;

  refreshMembers( *pFc );
  return true;
}

bool FreeCompanyMgr::command( Entity::Player& player, const std::string& message )
{
  std::istringstream input( message );
  std::string cmd;
  input >> cmd;
  if( cmd != "!fc" || !Common::isOfflineSession() )
    return false;

  std::string sub;
  std::string rest;
  input >> sub;
  std::getline( input >> std::ws, rest );
  rest.erase( rest.find_last_not_of( " \t\r\n" ) + 1 );

  auto reply = [ & ]( const std::string& text )
  {
    Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, text );
  };

  // deny all fc commands while in a duty
  auto pZone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( player.getTerritoryId() );
  if( pZone && pZone->getAsInstanceContent() )
  {
    reply( "Free company commands cannot be used while in a duty." );
    return true;
  }

  auto pFc = getPlayerFreeCompany( player.getCharacterId() );

  if( sub == "info" || sub == "history" )
  {
    World::LivingWorld::companyInfo( player, rest, sub == "history" );
    return true;
  }

  if( sub == "create" )
  {
    if( pFc )
    {
      reply( "You are already in a free company." );
      return true;
    }
    std::istringstream restInput( rest );
    std::string tag, name;
    restInput >> tag;
    std::getline( restInput >> std::ws, name );
    if( tag.empty() || name.empty() )
    {
      reply( "Usage: !fc create <TAG> <Name>" );
      return true;
    }
    if( createFreeCompany( name, tag, player ) )
      reply( "Free company petition created for \"" + name + "\" [" + tag +
             "]. Sign companions with !fc sign <First Last>, then !fc submit 15000." );
    else
      reply( "Check level 25, Grand Company membership and name availability. Use 3-20 characters for the name and 1-5 for the tag." );
    return true;
  }

  if( sub == "sign" )
  {
    if( !pFc || pFc->getFcStatus() != Common::FreeCompanyStatus::InviteStart )
    {
      reply( "You have no pending free company petition." );
      return true;
    }
    if( rest.empty() )
    {
      reply( "Usage: !fc sign <First Last>" );
      return true;
    }
    if( inviteCompanion( player, rest, true ) )
      reply( rest + " has signed the petition." );
    else
      reply( "Could not add " + rest + " to the petition (saved companions only)." );
    return true;
  }

  if( sub == "invite" )
  {
    if( !pFc || pFc->getFcStatus() != Common::FreeCompanyStatus::Normal )
    {
      reply( "You have no active free company." );
      return true;
    }
    if( rest.empty() )
    {
      reply( "Usage: !fc invite <First Last>" );
      return true;
    }
    if( inviteCompanion( player, rest, false ) )
      reply( rest + " has joined " + pFc->getName() + "." );
    else
      reply( "Could not invite " + rest + " (saved companions only)." );
    return true;
  }

  if( sub == "submit" )
  {
    if( pFc && pFc->getFcStatus() == Common::FreeCompanyStatus::InviteStart )
    {
      reply( "The petition needs three signatures. Check !fc status for progress." );
      return true;
    }
    if( !pFc || pFc->getFcStatus() != Common::FreeCompanyStatus::InviteComplete )
    {
      reply( "You have no pending free company petition." );
      return true;
    }
    if( rest != "15000" )
    {
      reply( "Type !fc submit 15000 to confirm the 15000 gil registration fee." );
      return true;
    }
    if( submit( player ) )
      reply( "Free company petition submitted! " + pFc->getName() + " is now active." );
    else
      reply( "Submission failed. You need 3 signatures and 15000 gil." );
    return true;
  }

  if( sub == "status" )
  {
    if( !pFc )
    {
      reply( "You are not in a free company. Use !fc create <TAG> <Name>." );
      return true;
    }
    const auto status = pFc->getFcStatus() == Common::FreeCompanyStatus::Normal ? "Active" : "Petitioning";
    reply( pFc->getName() + " [" + pFc->getTag() + "] - " + status + " - " +
           std::to_string( pFc->getMemberIdList().size() ) + " member(s) - " +
           std::to_string( pFc->getCredit() ) + " company credits" );
    if( pFc->getFcStatus() != Common::FreeCompanyStatus::Normal )
      reply( std::to_string( pFc->getMemberIdList().size() - 1 ) + "/3 signatures" );
    return true;
  }

  if( sub == "members" )
  {
    if( !pFc )
    {
      reply( "You are not in a free company." );
      return true;
    }
    for( auto memberId : pFc->getMemberIdList() )
      reply( ( memberId == pFc->getMasterId() ? "Master - " : "Member - " ) + memberName( *pFc, memberId ) );
    return true;
  }

  if( sub == "cancel" )
  {
    if( rest != "confirm" )
    {
      reply( "Type !fc cancel confirm to cancel your petition." );
      return true;
    }
    if( !pFc || pFc->getFcStatus() == Common::FreeCompanyStatus::Normal )
    {
      reply( "You have no pending free company petition." );
      return true;
    }
    if( disband( player ) )
      reply( "Free company petition cancelled." );
    else
      reply( "Failed to cancel the petition." );
    return true;
  }

  if( sub == "disband" )
  {
    if( rest != "confirm" )
    {
      reply( "Type !fc disband confirm to disband your free company." );
      return true;
    }
    if( !pFc || pFc->getFcStatus() != Common::FreeCompanyStatus::Normal )
    {
      reply( "You have no active free company." );
      return true;
    }
    if( disband( player ) )
      reply( "Free company disbanded." );
    else
      reply( "Failed to disband the free company." );
    return true;
  }

  if( sub == "leave" )
  {
    if( rest != "confirm" )
    {
      reply( "Type !fc leave confirm to leave your free company." );
      return true;
    }
    if( !pFc )
    {
      reply( "You are not in a free company." );
      return true;
    }
    if( remove( player, player.getCharacterId() ) )
      reply( "You have left " + pFc->getName() + "." );
    else
      reply( "Failed to leave the free company." );
    return true;
  }

  if( sub == "kick" )
  {
    if( !pFc )
    {
      reply( "You are not in a free company." );
      return true;
    }
    if( pFc->getMasterId() != player.getCharacterId() )
    {
      reply( "Only the free company master can remove members." );
      return true;
    }
    if( rest.empty() )
    {
      reply( "Usage: !fc kick <First Last>" );
      return true;
    }
    uint64_t memberId = 0;
    for( auto id : pFc->getMemberIdList() )
    {
      if( memberName( *pFc, id ) == rest )
      {
        memberId = id;
        break;
      }
    }
    if( !memberId )
    {
      reply( "No member named \"" + rest + "\" was found." );
      return true;
    }
    if( memberId == player.getCharacterId() )
    {
      reply( "Use !fc leave confirm to leave the free company." );
      return true;
    }
    if( remove( player, memberId ) )
      reply( rest + " has been removed from " + pFc->getName() + "." );
    else
      reply( "Failed to remove " + rest + "." );
    return true;
  }

  if( sub == "name" )
  {
    if( !pFc )
    {
      reply( "You are not in a free company." );
      return true;
    }
    if( pFc->getMasterId() != player.getCharacterId() )
    {
      reply( "Only the free company master can rename the free company." );
      return true;
    }
    if( rest.empty() )
    {
      reply( "Usage: !fc name <Name>" );
      return true;
    }
    if( renameFreeCompany( pFc->getId(), rest, pFc->getTag(), player ) )
      reply( "Free company renamed to \"" + rest + "\"." );
    else
      reply( "Failed to rename the free company." );
    return true;
  }

  if( sub == "tag" )
  {
    if( !pFc )
    {
      reply( "You are not in a free company." );
      return true;
    }
    if( pFc->getMasterId() != player.getCharacterId() )
    {
      reply( "Only the free company master can change the tag." );
      return true;
    }
    if( rest.empty() )
    {
      reply( "Usage: !fc tag <TAG>" );
      return true;
    }
    if( renameFreeCompany( pFc->getId(), pFc->getName(), rest, player ) )
      reply( "Free company tag changed to [" + rest + "]." );
    else
      reply( "Failed to change the free company tag." );
    return true;
  }

  reply( "!fc create <TAG> <Name>, !fc sign <First Last>, !fc submit 15000, "
         "!fc info <TAG>, !fc history <TAG>, !fc status, !fc members" );
  reply( "!fc invite <First Last>, !fc kick <First Last>, !fc name <Name>, !fc tag <TAG>, "
         "!fc cancel confirm, !fc disband confirm, !fc leave confirm" );
  reply( "Use 3-20 characters for the name and 1-5 for the tag." );
  return true;
}

bool FreeCompanyMgr::dbUpdateFc( const FreeCompany& fc, const FreeCompany* previous )
{
  const auto rankData = encodeRanks( fc.ranks() );
  if( rankData.empty() )
    return false;

  if( previous )
  {
    for( const auto& memberEntry : fc.getMembers() )
    {
      if( !previous->getMemberDetails( memberEntry.first ) )
        return false;
    }
  }

  std::vector< uint8_t > repList( 24 );
  std::memcpy( repList.data(), fc.getGcReputationArr().data(), 24 );
  std::vector< uint8_t > activeActionList( 24 );
  std::memcpy( activeActionList.data(), fc.getActiveActionIdArr().data(), 24 );
  std::vector< uint8_t > activeActionLeftTimeList( 24 );
  std::memcpy( activeActionLeftTimeList.data(), fc.getActiveActionTimeLeftArr().data(), 24 );
  std::vector< uint8_t > stockActionList( 120 );
  std::memcpy( stockActionList.data(), fc.getActionStockArr().data(), 120 );
  const auto activityData = fc.history.encode();

  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  return runTransaction( db, [ & ]( Db::Transaction& tx )
  {
    tx.execute( Db::FC_UP,
                fc.getMasterId(),
                fc.getName(),
                fc.getTag(),
                fc.getCredit(),
                fc.getCreditAccumulated(),
                static_cast< uint32_t >( fc.getRank() ),
                fc.getPoints(),
                repList,
                fc.getCrest(),
                static_cast< uint32_t >( fc.getCreateDate() ),
                static_cast< uint32_t >( fc.getGrandCompany() ),
                static_cast< uint32_t >( static_cast< uint8_t >( fc.getFcStatus() ) ),
                fc.getFcBoard(),
                fc.getFcMotto(),
                activeActionList,
                activeActionLeftTimeList,
                stockActionList,
                rankData,
                static_cast< uint32_t >( fc.getActivity() ),
                static_cast< uint32_t >( fc.getRole() ),
                static_cast< uint32_t >( fc.getActiveTime() ),
                static_cast< uint32_t >( fc.getJoinRequest() ),
                activityData,
                static_cast< int64_t >( fc.getId() ) );

    if( !previous )
      return;

    for( const auto& [ characterId, member ] : fc.getMembers() )
    {
      const auto* prev = previous->getMemberDetails( characterId );
      if( prev->hierarchyId == member.hierarchyId && prev->memo == member.memo && prev->lastLogout == member.lastLogout )
        continue;

      tx.execute( Db::ZoneDbStatements::FC_MEMBERS_UP,
                  static_cast< uint32_t >( member.hierarchyId ),
                  static_cast< uint32_t >( member.lastLogout ),
                  member.memo,
                  characterId,
                  fc.getId() );
    }
  } );
}

std::vector< FreeCompanyPtr > FreeCompanyMgr::dbSelectFcsAll()
{
  std::vector< FreeCompanyPtr > fcList;
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  for( auto row : db.query( Db::FC_SEL_ALL ) )
  {
    /* FreeCompanyId, MasterCharacterId, FcName, FcTag, FcCredit, FcCreditAccumu, FcRank, FcPoint, CrestId, CreateDate, GrandCompanyID, "
                    "       ReputationList, FcStatus, FcBoard, FcMotto, ActiveActionList, ActiveActionLeftTimeList, StockActionList */
    uint64_t fcId = row.get< uint64_t >( 1 );
    uint64_t masterId = row.get< uint64_t >( 2 );
    std::string name = row.get< std::string >( 3 );
    std::string tag = row.get< std::string >( 4 );
    uint64_t credit = row.get< uint64_t >( 5 );
    uint64_t creditAcc = row.get< uint64_t >( 6 );
    uint8_t rank = row.get< uint8_t >( 7 );
    uint64_t points = row.get< uint64_t >( 8 );
    uint64_t crestId = row.get< uint64_t >( 9 );
    uint32_t creationDate = row.get< uint32_t >( 10 );
    uint8_t gcId = row.get< uint8_t >( 11 );
    auto reputationListVec = row.blob( 12 );
    uint8_t status = row.get< uint8_t >( 13 );
    std::string board = row.get< std::string >( 14 );
    std::string motto = row.get< std::string >( 15 );

    auto fcPtr = std::make_shared< FreeCompany >( fcId, name, tag, masterId, 0, row.get< uint64_t >( 25 ) );
    fcPtr->setCredit( credit );
    fcPtr->setCreditAccumulated( creditAcc );
    fcPtr->setRank( rank );
    fcPtr->setPoints( points );
    fcPtr->setCrest( crestId );
    fcPtr->setCreateDate( creationDate );
    fcPtr->setGrandCompany( gcId );
    fcPtr->setFcStatus( static_cast< Common::FreeCompanyStatus >( status ) );
    fcPtr->setFcBoard( board );
    fcPtr->setFcMotto( motto );
    fcPtr->setActivity( static_cast< uint16_t >( row.get< uint32_t >( 20 ) ) );
    fcPtr->setRole( static_cast< uint16_t >( row.get< uint32_t >( 21 ) ) );
    fcPtr->setActiveTime( static_cast< uint8_t >( row.get< uint32_t >( 22 ) ) );
    fcPtr->setJoinRequest( static_cast< uint8_t >( row.get< uint32_t >( 23 ) ) );
    const auto activityData = row.blob( 24 );
    if( activityData.size() != 0 )
      fcPtr->history.decode( { activityData.begin(), activityData.end() } );
    if( reputationListVec.size() >= 24 )
    {
      std::array< uint64_t, 3 > repArr{};
      std::memcpy( repArr.data(), reputationListVec.data(), 24 );
      fcPtr->setGcReputationArr( repArr );
    }
    auto activeActionListVec = row.blob( 16 );
    if( activeActionListVec.size() >= 24 )
    {
      std::array< uint64_t, 3 > activeArr{};
      std::memcpy( activeArr.data(), activeActionListVec.data(), 24 );
      fcPtr->getActiveActionIdArr() = activeArr;
    }
    auto activeActionLeftTimeListVec = row.blob( 17 );
    if( activeActionLeftTimeListVec.size() >= 24 )
    {
      std::array< uint64_t, 3 > activeLeftArr{};
      std::memcpy( activeLeftArr.data(), activeActionLeftTimeListVec.data(), 24 );
      fcPtr->getActiveActionTimeLeftArr() = activeLeftArr;
    }
    auto stockActionListVec = row.blob( 18 );
    if( stockActionListVec.size() >= 120 )
    {
      std::array< uint64_t, 15 > stockArr{};
      std::memcpy( stockArr.data(), stockActionListVec.data(), 120 );
      fcPtr->getActionStockArr() = stockArr;
    }
    CompanyRanks ranks;
    const auto rankData = row.blob( 19 );
    if( rankData.size() != 0 && !decodeRanks< uint8_t >( { rankData.begin(), rankData.end() }, ranks ) )
    {
      Logger::error( "FreeCompanyMgr: Invalid rank data for company {} ({} bytes)", fcId, rankData.size() );
      continue;
    }
    fcPtr->ranks() = std::move( ranks );
    fcList.push_back( fcPtr );
  }
  return fcList;
}

std::vector< FreeCompany::FcMember > FreeCompanyMgr::dbSelectMembersByFc( uint64_t fcId )
{
  std::vector< FreeCompany::FcMember > memberList;
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

  /* FcMemberId, HierarchyType, LastLogout, FcMemo */
  for( auto row : db.query( Db::FC_MEMBERS_SEL_FC, fcId ) )
  {
    struct FreeCompany::FcMember member;
    member.characterId = row.get< uint64_t >( 1 );
    member.hierarchyId = row.get< uint8_t >( 2 );
    member.lastLogout = row.get< uint32_t >( 3 );
    member.memo = row.get< std::string >( 4 );
    memberList.push_back( member );
  }
  return memberList;
}
