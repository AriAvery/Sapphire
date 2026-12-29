#pragma once

#include "ForwardsZone.h"
#include <Exd/Structs.h>

namespace Sapphire::Entity
{
  struct SubActor;
}

namespace Sapphire::Data
{
  struct Action;
  using ActionPtr = std::shared_ptr< Action >;

  struct ItemAction;
  using ItemActionPtr = std::shared_ptr< ItemAction >;
}

namespace Sapphire::World::Action
{
  struct ActionEntry;
}

namespace Sapphire::World::Manager
{
  class ActionMgr
  {
  public:
    ActionMgr() = default;
    ~ActionMgr() = default;

    bool cacheActionLut();
    bool cacheActionShapeLut();

    void handleItemManipulationAction( Entity::Player& player, uint32_t actionId, uint32_t requestId );
    bool handleTargetedAction( Entity::Chara& chara, uint32_t actionId, uint64_t targetId, uint32_t requestId,
                               uint16_t fallbackPotency = 0, const Action::ActionEntry* enemySkill = nullptr );
    void handlePlacedAction( Entity::Chara& chara, uint32_t actionId, Common::Vector3 pos, uint32_t requestId, uint64_t targetId = Common::INVALID_GAME_OBJECT_ID64 );

    void handleItemAction( Entity::Player& player, uint32_t itemKey, uint16_t itemSourceSlot,
                           uint16_t itemSourceContainer, uint32_t requestId );

    void handleEventItemAction( Entity::Player& player, uint32_t itemId,
                                std::shared_ptr< Excel::ExcelStruct< Excel::EventItem > > itemActionData, uint32_t sequence, uint64_t targetId );

    void handlePlacedEventItemAction( Entity::Player& player, uint32_t itemId,
                                      std::shared_ptr< Excel::ExcelStruct< Excel::EventItem > > itemActionData, uint32_t sequence, Common::Vector3 targetPos );

    void handleMountAction( Entity::Player& player, uint16_t mountId,
                            std::shared_ptr< Excel::ExcelStruct< Excel::Action > > actionData, uint64_t targetId, uint32_t sequence );

    bool actionHasCastTime( uint32_t actionId );
    bool handleSubActorAction( Entity::BNpc& src, Entity::SubActor& actor, uint32_t actionId,
                               uint32_t targetId, const Common::Vector3& targetPos, uint16_t fallbackPotency = 0 );

  private:
    bool bootstrapAction( Entity::Chara& src, Action::ActionPtr currentAction, std::shared_ptr< Excel::ExcelStruct< Excel::Action > > actionData, Action::ActionPtr* pSlot = nullptr );

    // item action handlers
    void handleItemActionVFX( Entity::Player& player, uint32_t itemId, uint16_t vfxId );
  };
}
