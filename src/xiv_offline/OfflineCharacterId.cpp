#include "OfflineCharacterId.h"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <string>

uint64_t Sapphire::Api::getOfflineCharacterId( uint64_t lastAllocated )
{
  if( const auto* profile = std::getenv( "XIV_OFFLINE_LAST_PROFILE" ) )
  {
    const uint64_t id = std::stoull( profile );
    if( id >= FirstOfflineId && id <= LastOfflineId )
      lastAllocated = std::max( lastAllocated, id );
  }
  if( lastAllocated >= LastOfflineId )
    throw std::runtime_error( "Offline character ID range exhausted" );
  return lastAllocated + 1;
}
