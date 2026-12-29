#pragma once

#include <ForwardsZone.h>

namespace Sapphire::World
{
  struct Fate;
}

namespace Sapphire::Network::Util::Packet
{
  void sendFateContext( Entity::Player& player, const Sapphire::World::Fate& fate );
  void sendFateTransition( Entity::Player& player, const Sapphire::World::Fate& fate );
  void sendFateProgress( Entity::Player& player, uint16_t fateId, uint8_t progress );
  void sendFateInventory( Entity::Player& player, uint16_t fateId, uint8_t count );
  void sendFateActor( Entity::Player& player, const Sapphire::World::Fate& fate, uint32_t actorId );
  void sendFateReward( Entity::Player& player, uint16_t fateId, uint8_t rank, uint32_t exp, uint32_t gil, uint32_t seals );
}// namespace Sapphire::Network::Util::Packet
