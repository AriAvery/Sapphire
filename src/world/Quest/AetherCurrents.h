#pragma once

#include <ForwardsZone.h>
#include <array>
#include <cstdint>
#include <cstddef>
#include <optional>
#include <vector>

namespace Sapphire::World
{
  class AetherCurrents
  {
  public:
    using Flags = std::array< uint8_t, 10 >;

    void restore( Entity::Player& player, const std::vector< uint8_t >& saved );
    void onQuest( Entity::Player& player, uint16_t questId, bool complete );
    void onTalk( Entity::Player& player, uint64_t actorId, uint32_t handler );

    const Flags& flags() const { return m_flags; }
    uint8_t completedAreas() const;
    bool permitsFlight( uint16_t territory ) const;

  private:
    struct Progress
    {
      uint8_t completed = 0;
      uint8_t areaId = 0;
      bool permitted = false;
    };

    Progress progress( uint16_t territory = 0, std::optional< size_t > current = {} ) const;
    bool attuned( size_t index ) const;
    void change( Entity::Player& player, uint32_t handler, bool enable );

    Flags m_flags{};
  };
}
