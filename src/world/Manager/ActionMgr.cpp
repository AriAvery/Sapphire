#include "ActionMgr.h"
#include "PlayerMgr.h"

#include "Action/ActionLutData.h"
#include "Action/ActionShapeLutData.h"
#include "Action/Action.h"
#include "Action/ItemAction.h"
#include "Action/EventItemAction.h"
#include "Action/MountAction.h"
#include "Action/ItemManipulationAction.h"
#include "Script/ScriptMgr.h"
#include "Actor/Player.h"
#include "Actor/BNpc.h"

#include <Service.h>
#include <Exd/ExdData.h>

#include <Network/PacketWrappers/EffectPacket.h>
#include <Network/CommonActorControl.h>
#include <Network/Util/PacketUtil.h>

using namespace Sapphire;
using namespace Sapphire::World::Manager;

bool ActionMgr::cacheActionLut()
{
  return Action::ActionLutData::cacheActions();
}

bool ActionMgr::cacheActionShapeLut()
{
  return Action::ActionShapeLutData::cacheShapes();
}

void ActionMgr::handlePlacedAction( Entity::Chara& chara, uint32_t actionId, Common::Vector3 pos, uint32_t requestId, uint64_t targetId )
{
  auto action = Action::make_Action( chara.getAsChara(), actionId, requestId );

  action->setPos( pos );
  action->setTargetId( targetId );
  action->setRot( chara.getRot() );

  if( !action->init() )
    return;

  auto actionData = action->getActionData();

  if( chara.isPlayer() && actionData->data().Category == static_cast< uint8_t >( Common::ActionCategory::LimitBreak ) &&
      !actionData->data().SelectGround )
    return;
  if( chara.isPlayer() )
    PlayerMgr::sendDebug( *chara.getAsPlayer(), "got aoe act: {0}", actionData->getString( actionData->data().Text.Name ) );

  if( !actionData->data().EffectRange )
  {
    // not an action that has an aoe, cancel it
    action->interrupt();
    return;
  }

  bootstrapAction( chara, action, actionData );
}

void ActionMgr::handleItemManipulationAction( Entity::Player& player, uint32_t actionId, uint32_t sequence )
{
  auto action = Action::make_ItemManipulationAction( player.getAsPlayer(), actionId, sequence, nullptr, 2500 );// todo: maybe the delay can be retrieved from data

  if( !action->init() )
    return;

  player.setCurrentAction( action );
  action->start();
}

bool ActionMgr::handleTargetedAction( Entity::Chara& src, uint32_t actionId, uint64_t targetId, uint32_t requestId,
                                      uint16_t fallbackPotency, const Action::ActionEntry* enemySkill )
{
  auto action = Action::make_Action( src.getAsChara(), actionId, requestId );

  action->setTargetId( targetId );
  action->setPos( src.getPos() );
  action->setRot( src.getRot() );

  if( !action->init( fallbackPotency, enemySkill ) )
    return false;

  auto actionData = action->getActionData();

  if( src.isPlayer() && actionData->data().Category == static_cast< uint8_t >( Common::ActionCategory::LimitBreak ) &&
      actionData->data().SelectGround )
    return false;
  return bootstrapAction( src, action, actionData );
}

void ActionMgr::handleItemAction( Entity::Player& player, uint32_t itemKey, uint16_t itemSourceSlot,
                                  uint16_t itemSourceContainer, uint32_t requestId )
{
  Action::ItemAction action( player.getAsChara(), itemKey, itemSourceSlot, itemSourceContainer, requestId );
  action.start();
}

void ActionMgr::handleEventItemAction( Sapphire::Entity::Player& player, uint32_t itemId,
                                       Excel::ExcelStructPtr< Excel::EventItem > itemActionData,
                                       uint32_t sequence, uint64_t targetId )
{
  auto action = Action::make_EventItemAction( player.getAsChara(), itemId, itemActionData, sequence, targetId );
  if( !action->init() )
    return;

  if( itemActionData->data().CastTime )
  {
    player.setCurrentAction( action );
  }

  action->start();
}

void ActionMgr::handlePlacedEventItemAction( Sapphire::Entity::Player& player, uint32_t itemId,
                                             Excel::ExcelStructPtr< Excel::EventItem > itemActionData,
                                             uint32_t sequence, Common::Vector3 targetPos )
{
  auto action = Action::make_EventItemAction( player.getAsChara(), itemId, itemActionData, sequence, targetPos, Common::CastType::Circle );
  if( !action->init() )
    return;

  if( itemActionData->data().CastTime )
  {
    player.setCurrentAction( action );
  }

  action->start();
}

void ActionMgr::handleMountAction( Entity::Player& player, uint16_t mountId,
                                   Excel::ExcelStructPtr< Excel::Action > actionData, uint64_t targetId,
                                   uint32_t sequence )
{
  PlayerMgr::sendDebug( player, "setMount: {0}", mountId );

  auto action = Action::make_MountAction( player.getAsPlayer(), mountId, sequence, actionData );

  action->setTargetId( targetId );

  if( !action->init() )
    return;

  bootstrapAction( player, action, actionData );
}

bool ActionMgr::handleSubActorAction( Entity::BNpc& src, Entity::SubActor& actor, uint32_t actionId,
                                      uint32_t targetId, const Common::Vector3& targetPos, uint16_t fallbackPotency )
{
  if( actor.pAction )
    return false;

  auto pAction = Action::make_Action( src.getAsChara(), actionId, 0 );
  pAction->setTargetId( actor.actorId && targetId == src.getId() ? actor.actorId : targetId );
  pAction->setCastOrigin( actor.pos, actor.actorId );
  pAction->setPos( targetPos );
  pAction->setRot( actor.rot );
  if( !pAction->init( fallbackPotency ) )
    return false;

  return bootstrapAction( src, pAction, pAction->getActionData(), &actor.pAction );
}

bool ActionMgr::bootstrapAction( Entity::Chara& src, Action::ActionPtr currentAction,
                                 Excel::ExcelStructPtr< Excel::Action > actionData, Action::ActionPtr* pSlot )
{
  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
  scriptMgr.onBeforeBootstrap( *currentAction );
  if( currentAction->isInterrupted() )
    return false;
  if( src.isPlayer() && src.getCurrentAction() &&
      actionData->data().Category == static_cast< uint8_t >( Common::ActionCategory::LimitBreak ) )
    return false;

  auto failure = Action::RequestFailure::ConditionDenied;
  if( src.hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) ||
      src.hasStatusEffectByFlag( Common::StatusEffectFlag::LockControl ) ||
      !currentAction->preCheck( &failure ) )
  {
    // A rejected request never owned the cast slot or the active timer.
    if( src.isPlayer() && currentAction->getRequestId() && currentAction->getActionKind() == Common::ACTION_KIND_NORMAL )
    {
      auto player = src.getAsPlayer();
      Network::Util::Packet::sendActorControlSelf( *player, src.getId(), Network::ActorControl::ActionError,
                                                   static_cast< uint32_t >( failure ), currentAction->getActionKind(),
                                                   currentAction->getId(), 0, 0, currentAction->getRequestId() );
      Network::Util::Packet::sendCondition( *player );
    }
    else
    {
      currentAction->interrupt();
    }
    return false;
  }


  if( pSlot ? *pSlot : src.getCurrentAction() )
  {
    if( src.isPlayer() )
    {
      auto& player = *src.getAsPlayer();
      PlayerMgr::sendDebug( player, "Skill queued: {0}", currentAction->getId() );
      player.setQueuedAction( currentAction );
      return true;
    }
    return false;
  }
  else
  {
    currentAction->prepareSpellCast();
    // if we have a cast time we want to associate the action with the player so update is called
    if( currentAction->hasCastTime() )
    {
      if( pSlot )
        *pSlot = currentAction;
      else
        src.setCurrentAction( currentAction );
    }

    // The swing timer belongs to the auto-attack scheduler. Starting a weaponskill
    // must not postpone the next swing of a slower weapon.
    currentAction->start();
    return !currentAction->isInterrupted();
  }
}

bool ActionMgr::actionHasCastTime( uint32_t actionId )//TODO: Add logic for special cases
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto actionInfoPtr = exdData.getRow< Excel::Action >( actionId );
  if( !actionInfoPtr )
    return false;

  if( actionInfoPtr->data().ComboContinue )
    return false;

  return actionInfoPtr->data().CastTime != 0;
}
