#pragma once

#include <cstdint>

namespace Sapphire::Api
{
  constexpr uint64_t FirstOfflineId = 0x0040FF1400000001ULL;
  constexpr uint64_t LastOfflineId = 0x0040FF14FFFFFFFFULL;
  uint64_t getOfflineCharacterId( uint64_t lastAllocated );
}// namespace Sapphire::Api
