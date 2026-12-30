#include "OfflineCharacterId.h"

#include <Database/DatabaseDef.h>
#include <algorithm>
#include <cstdlib>
#include <mutex>
#include <stdexcept>
#include <string>

uint64_t Sapphire::Api::getOfflineCharacterId( bool allocate )
{
  // The client uses all 16 hexadecimal digits of CharacterId for FFXIV_CHR folders.
  constexpr uint64_t first = 0x0040FF1400000001ULL;
  constexpr uint64_t last = 0x0040FF14FFFFFFFFULL;
  static std::mutex mutex;
  static uint64_t lastAllocated = first - 1;
  std::scoped_lock lock( mutex );

  auto row = g_charaDb.queryOne( "SELECT COALESCE(MAX(CharacterId), 0) AS MaxCharacterId FROM charainfo WHERE CharacterId BETWEEN " +
                                 std::to_string( first ) + " AND " + std::to_string( last ) );
  if( !row )
    throw std::runtime_error( "Unable to check offline character IDs" );

  lastAllocated = std::max( lastAllocated, row->get< uint64_t >( Mysql::Column( "MaxCharacterId" ) ) );
  if( const auto* profile = std::getenv( "XIV_OFFLINE_LAST_PROFILE" ) )
  {
    const uint64_t id = std::stoull( profile );
    if( id >= first && id <= last )
      lastAllocated = std::max( lastAllocated, id );
  }
  if( lastAllocated >= last )
    throw std::runtime_error( "Offline character ID range exhausted" );

  // Name checks preview the next ID. Only character creation consumes it.
  const auto next = lastAllocated + 1;
  if( allocate )
    lastAllocated = next;
  return next;
}
