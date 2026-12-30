#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include "ForwardsZone.h"

namespace Sapphire::World
{
  class HuntBills
  {
  public:
    enum Slot : uint8_t
    {
      Allied,
      ClanOne,
      ClanTwo,
      ClanThree,
      AlliedElite,
      ClanElite,
      Count
    };

    using Variants = std::array< uint8_t, Count >;

    bool restore( const std::vector< uint8_t >& offers, const std::vector< uint8_t >& accepted );
    void refreshOffers( Entity::Player& player );
    void accept( Entity::Player& player, uint32_t slot, uint32_t variant );
    void discard( Entity::Player& player, uint32_t slot, uint32_t variant );

    const Variants& offers() const { return m_offers; }
    const Variants& accepted() const { return m_accepted; }

  private:
    bool save( Entity::Player& player, uint32_t slot, uint8_t variant );

    Variants m_offers{};
    Variants m_accepted{};
  };
}
