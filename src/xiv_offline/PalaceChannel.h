#pragma once

#include "PalaceHud.h"

#ifdef _WIN32
#include <windows.h>
#include <cstring>

namespace Sapphire::World::Palace
{
  // Both ends inherit the launcher's random session name. A missing HUD
  // or a busy reader must never stall the world update.
  class HudChannel
  {
    HANDLE mutex{}, mapping{};
    void* view{};

    bool lock() const
    {
      if( !view || !mutex )
        return false;
      const auto result = WaitForSingleObject( mutex, 0 );
      return result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
    }

  public:
    HudChannel()
    {
      wchar_t session[128]{};
      const auto length = GetEnvironmentVariableW( L"XIV_OFFLINE_SESSION", session, 128 );
      if( !length || length >= 128 )
        return;
      const auto name = std::wstring( session ) + L".palace.v5";
      mutex = CreateMutexW( nullptr, FALSE, ( name + L".lock" ).c_str() );
      mapping = CreateFileMappingW( INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof( HudState ), name.c_str() );
      if( mapping )
        view = MapViewOfFile( mapping, FILE_MAP_WRITE, 0, 0, sizeof( HudState ) );
    }
    HudChannel( const HudChannel& ) = delete;
    HudChannel& operator=( const HudChannel& ) = delete;
    ~HudChannel()
    {
      if( view ) UnmapViewOfFile( view );
      if( mapping ) CloseHandle( mapping );
      if( mutex ) CloseHandle( mutex );
    }
    void publish( const HudState& state )
    {
      if( !lock() ) return;
      std::memcpy( view, &state, sizeof( state ) );
      ReleaseMutex( mutex );
    }
    void clear( uint32_t instance )
    {
      if( !lock() ) return;
      HudState state;
      std::memcpy( &state, view, sizeof( state ) );
      if( state.instance == instance )
        std::memset( view, 0, sizeof( state ) );
      ReleaseMutex( mutex );
    }
    void read( HudState& state ) const
    {
      if( !lock() ) return;
      std::memcpy( &state, view, sizeof( state ) );
      ReleaseMutex( mutex );
    }
  };
}
#endif
