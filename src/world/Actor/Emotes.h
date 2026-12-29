#pragma once

#include <cstdint>
#include <set>

namespace Sapphire::Entity
{
  class Player;

  namespace Emotes
  {
    enum Flag : uint32_t
    {
      MotionOnly = 1,
      LogOnly = 2
    };

    void play( Player& actor, const std::set< uint64_t >& viewers, uint32_t emoteId, uint32_t flags, uint64_t targetId );
    void leaveMode( Player& actor, const std::set< uint64_t >& viewers );
  }
}
