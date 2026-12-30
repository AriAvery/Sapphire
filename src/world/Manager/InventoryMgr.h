#pragma once
#include "ForwardsZone.h"

namespace Sapphire::World::Manager
{

  class InventoryMgr
  {
  public:
    InventoryMgr() = default;

    /*!
     * @brief Sends an item container to a player
     *
     * This does no checks on the container itself. You can send another players inventory to a different
     * player if you so wish - not that you should
     *
     * Automagically manages inventory packet sequencing.
     *
     * @param player The player to send the container to
     * @param container The container to send to the player
     */
    void sendInventoryContainer( Sapphire::Entity::Player& player, Sapphire::ItemContainerPtr container );
  };

}
