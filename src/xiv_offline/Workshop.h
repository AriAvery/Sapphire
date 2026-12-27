#pragma once

#include <ForwardsZone.h>
#include <CommonGen.h>
#include <string>
#include <cstdint>

namespace Sapphire::World::Workshop
{
  uint32_t relicRecipe( Common::ClassJob job, uint32_t product );
  uint32_t ixalRecipe( Common::ClassJob job, uint32_t product );
  bool handleCommand( Entity::Player& player, const std::string& message );
  void startCraft( Entity::Player& player, uint32_t mode, uint32_t recipe, uint32_t count, uint64_t now = 0 );
  void cancelCraft( Entity::Player& player );
  void update( Entity::Player& player, uint64_t now );
  void repairEquipment( Entity::Player& player, bool self, uint32_t storage, uint32_t slot, uint32_t item );
  void openGatheringLog( Entity::Player& player );
  void wear( Entity::Player& player );
  void logout( Entity::Player& player );
}
