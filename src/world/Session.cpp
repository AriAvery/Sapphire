#include <filesystem>

#include <Util/Util.h>
#include <Network/PacketContainer.h>
#include <Logging/Logger.h>
#include <Database/CharacterLease.h>
#include <Service.h>

#include "Network/GameConnection.h"
#include "Actor/Player.h"
#include "Notifications/SessionEvents.h"
#include "WorldServer.h"
#include "Manager/PlayerMgr.h"

#include "Session.h"

using namespace Sapphire::World::Manager;
namespace fs = std::filesystem;

Sapphire::World::Session::Session( uint32_t entityId, const Notifications::SessionEvents& events ) :
  m_entityId( entityId ),
  m_events( events ),
  m_lastDataTime( Common::Util::getTimeSeconds() ),
  m_lastSqlTime( Common::Util::getTimeSeconds() ),
  m_isValid( false ),
  m_isReplaying( false ),
  m_lastPing( 0 )
{
  m_connectTimeMs = Common::Util::getTimeMs();
}

Sapphire::World::Session::~Session() = default;

void Sapphire::World::Session::setZoneConnection( Network::GameConnectionPtr pZoneCon )
{
  pZoneCon->m_conType = Network::ConnectionType::Zone;
  m_pZoneConnection = pZoneCon;
}

void Sapphire::World::Session::setChatConnection( Network::GameConnectionPtr pChatCon )
{
  pChatCon->m_conType = Network::ConnectionType::Chat;
  m_pChatConnection = pChatCon;
}

Sapphire::Network::GameConnectionPtr Sapphire::World::Session::getZoneConnection() const
{
  return m_pZoneConnection;
}

Sapphire::Network::GameConnectionPtr Sapphire::World::Session::getChatConnection() const
{
  return m_pChatConnection;
}

bool Sapphire::World::Session::loadPlayer()
{
  auto& playerMgr = Common::Service< World::Manager::PlayerMgr >::ref();

  m_isValid = false;

  const auto& config = Common::Service< WorldServer >::ref().getConfig().global.database;
  auto lease = std::make_unique< Db::CharacterLease >( config );
  const auto id = lease->claim( m_entityId );
  if( !id )
    return false;

  m_pPlayer = playerMgr.syncPlayer( id );
  if( !m_pPlayer )
    return false;

  m_lease = std::move( lease );
  m_isValid = true;
  return true;
}

void Sapphire::World::Session::notifyLogin()
{
  if( m_lifecycle != Lifecycle::AwaitingLogin || !m_pPlayer )
    return;

  m_lifecycle = Lifecycle::LoggedIn;
  m_events.loggedIn.publish( { *m_pPlayer, *this } );
}

void Sapphire::World::Session::close()
{
  if( m_lifecycle == Lifecycle::Closed )
    return;

  m_isValid = false;
  if( m_pPlayer )
  {
    // A failed final save keeps the session reserved for retry, without
    // publishing a second logout or running another gameplay tick.
    if( m_lifecycle != Lifecycle::Saving )
    {
      m_lifecycle = Lifecycle::Saving;
      m_pPlayer->setConnected( false );
      m_events.loggedOut.publish( { *m_pPlayer, *this } );
    }
    m_pPlayer->unload();
  }
  m_lease.reset();
  m_lifecycle = Lifecycle::Closed;

  if( m_pZoneConnection )
    m_pZoneConnection->disconnect();

  if( m_pChatConnection )
    m_pChatConnection->disconnect();
}

uint32_t Sapphire::World::Session::getId() const
{
  return m_entityId;
}

int64_t Sapphire::World::Session::getLastDataTime() const
{
  return m_lastDataTime;
}

int64_t Sapphire::World::Session::getLastSqlTime() const
{
  return m_lastSqlTime;
}

bool Sapphire::World::Session::isValid() const
{
  return m_isValid;
}

void Sapphire::World::Session::updateLastDataTime()
{
  m_lastDataTime = Common::Util::getTimeSeconds();
}

void Sapphire::World::Session::updateLastSqlTime()
{
  m_lastSqlTime = Common::Util::getTimeSeconds();
}

void Sapphire::World::Session::startReplay( const std::string& path )
{
  if( !fs::exists( path ) )
  {
    PlayerMgr::sendDebug( *getPlayer(), "Couldn't find folder {}.", path );
    return;
  }

  m_replayCache.clear();

  std::vector< std::tuple< uint64_t, std::string > > loadedSets;

  for( auto it = fs::directory_iterator( fs::path( path ) );
       it != fs::directory_iterator(); ++it )
  {
    // Get the filename of the current element
    auto fileName = it->path().filename().string();
    auto unixTime = std::stoull( fileName.substr( 0, 14 ) );

    if( unixTime > 1000000000 )
    {
      loadedSets.emplace_back( unixTime, it->path().string() );
    }
  }

  sort( loadedSets.begin(), loadedSets.end(),
        []( const std::tuple< uint64_t, std::string >& left, const std::tuple< uint64_t, std::string >& right )
        {
          return std::get< 0 >( left ) < std::get< 0 >( right );
        } );

  uint64_t startTime = std::get< 0 >( loadedSets.at( 0 ) );

  for( auto set : loadedSets )
  {
    uint64_t setTime = std::get< 0 >( set );
    m_replayCache.emplace_back( Common::Util::getTimeMs() + ( ( setTime - startTime ) / 1 ), std::get< 1 >( set ) );

    Logger::info( "Registering {0} for {1}, oldTime {2}", std::get< 1 >( set ), setTime - startTime, setTime );
  }

  PlayerMgr::sendDebug( *getPlayer(), "Registered {0} sets for replay", m_replayCache.size() );
  m_isReplaying = true;
}

void Sapphire::World::Session::stopReplay()
{
  m_isReplaying = false;
  m_replayCache.clear();
}

void Sapphire::World::Session::processReplay()
{
  int at = 0;
test:
  for( const auto& set : m_replayCache )
  {
    if( ( std::get< 0 >( set ) ) <= Common::Util::getTimeMs() )
    {
      m_pZoneConnection->injectPacket( std::get< 1 >( set ), *getPlayer().get() );
      m_replayCache.erase( m_replayCache.begin() + at );

      Logger::info( "Sent for {0}, left: {1}", std::get< 1 >( set ), std::to_string( m_replayCache.size() ) );
      goto test;
    }
    at++;
  }

  if( m_replayCache.empty() )
    m_isReplaying = false;
}

void Sapphire::World::Session::sendReplayInfo()
{
  std::string message = std::to_string( m_replayCache.size() ) + " Sets left in cache, ";

  if( m_isReplaying )
    message += " is active";
  else
    message += " is idle";

  PlayerMgr::sendDebug( *getPlayer(), message );
}

void Sapphire::World::Session::processOutQueue()
{
  if( !m_pZoneConnection )
    return;

  m_pZoneConnection->processOutQueue();
}

void Sapphire::World::Session::processChatQueues()
{
  if( m_pChatConnection )
  {
    m_pChatConnection->processInQueue();
    m_pChatConnection->processOutQueue();
  }
}

void Sapphire::World::Session::processInQueue()
{
  if( !m_pZoneConnection )
    return;

  m_pZoneConnection->processInQueue();
}

void Sapphire::World::Session::update() try
{
  if( m_isReplaying )
    processReplay();

  processInQueue();

  m_pPlayer->update( Common::Util::getTimeMs() );
  Common::Service< World::Manager::PlayerMgr >::ref().onUpdate( *m_pPlayer, Common::Util::getTimeMs() );

  if( Common::Util::getTimeSeconds() - static_cast< uint32_t >( getLastSqlTime() ) > 10 )
  {
    if( !m_lease->alive() )
    {
      m_isValid = false;
      throw Mysql::Error( "Lost the character login lease" );
    }
    m_pPlayer->updateSql();
    updateLastSqlTime();
  }

  processOutQueue();
  processChatQueues();
}
catch( const Mysql::Error& error )
{
  Logger::error( "Database operation failed for session {}: {}", getId(), error.what() );
}

Sapphire::Entity::PlayerPtr Sapphire::World::Session::getPlayer() const
{
  return m_pPlayer;
}

void Sapphire::World::Session::setLastPing( uint32_t ping )
{
  m_lastPing = ping;
}

uint32_t Sapphire::World::Session::getLastPing() const
{
  return m_lastPing;
}

uint64_t Sapphire::World::Session::getConnectTimeMs() const
{
  return m_connectTimeMs;
}
