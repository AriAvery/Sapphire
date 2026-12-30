#include "WorldServer.h"
#include "OfflineSession.h"

#include <Logging/Logger.h>
#include <chrono>
#include <thread>

using namespace Sapphire;
using namespace Sapphire::World;

void OfflineSession::start()
{
#ifdef _WIN32
  if( m_events.ready )
    SetEvent( m_events.ready );
#endif
}

bool OfflineSession::waitForTick( WorldServer& server )
{
#ifdef _WIN32
  if( !m_events.stop )
  {
    std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
    return true;
  }

  while( server.isRunning() && WaitForSingleObject( m_events.stop, 0 ) != WAIT_OBJECT_0 )
  {
    const bool connected = server.waitForPlayer();
    if( connected != m_active )
    {
      m_active = connected;
      if( m_active )
        SetEvent( m_events.active );
      else
        ResetEvent( m_events.active );

      Logger::info( m_active ? "Offline world awake" : "Offline world sleeping" );
    }
    if( connected )
    {
      std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
      return true;
    }
  }
  return false;
#else
  std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
  return true;
#endif
}
