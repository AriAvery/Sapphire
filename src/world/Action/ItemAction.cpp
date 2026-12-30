#include "ItemAction.h"
#include "FreeCompany/FcBonuses.h"

#include <algorithm>
#include <array>
#include <unordered_map>
#include <Exd/ExdData.h>
#include <Service.h>
#include <Network/CommonActorControl.h>
#include <Util/Util.h>

#include "Actor/Player.h"
#include "Inventory/Item.h"
#include "Manager/PlayerMgr.h"
#include "Manager/MgrUtil.h"
#include "Manager/TerritoryMgr.h"
#include "Network/PacketWrappers/EffectPacket.h"
#include "Network/PacketWrappers/EffectPacket1.h"
#include "Network/Util/PacketUtil.h"
#include "StatusEffect/StatusEffect.h"
#include "Territory/Territory.h"

using namespace Sapphire;
using namespace Sapphire::World::Action;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

namespace
{
  constexpr uint32_t HqItemOffset = 1000000;
  constexpr uint16_t HqFoodOffset = 10000;
  constexpr uint16_t Medicated = 49;

  uint32_t recovery( uint32_t maximum, const uint16_t* args )
  {
    return std::min< uint32_t >( maximum * args[ 0 ] / 100, args[ 1 ] );
  }

  struct ItemBonus
  {
    uint8_t param;
    bool relative;
    int32_t value;
    int32_t limit;
    int32_t hqValue;
    int32_t hqLimit;
  };

  using ItemBonuses = std::array< ItemBonus, 3 >;

  int32_t number( const xiv::exd::Field& field )
  {
    return std::visit( []( auto value ) -> int32_t {
      if constexpr( std::is_arithmetic_v< decltype( value ) > )
        return static_cast< int32_t >( value );
      return 0;
    }, field );
  }

  const ItemBonuses* foodRow( uint16_t id )
  {
    // The packed ItemFood struct predates the 3.3 sheet's 16-bit caps.
    // Decode the three groups once. Re-reading the raw sheet appends fields to each row.
    static const auto bonuses = [] {
      std::unordered_map< uint32_t, ItemBonuses > result;
      auto& exd = Common::Service< Data::ExdData >::ref();
      auto& sheet = exd.getExdData()->get_category( "ItemFood" ).get_data( xiv::exd::Language::en );
      for( const auto& [ key, row ] : sheet.get_rows() )
      {
        if( row.size() < 18 )
          continue;

        auto& params = result[ key ];
        for( size_t i = 0; i < params.size(); ++i )
        {
          const auto offset = i * 6;
          params[ i ] = { static_cast< uint8_t >( number( row[ offset ] ) ), number( row[ offset + 1 ] ) != 0,
                          number( row[ offset + 2 ] ), number( row[ offset + 3 ] ),
                          number( row[ offset + 4 ] ), number( row[ offset + 5 ] ) };
        }
      }
      return result;
    }();

    const auto it = bonuses.find( id );
    return it != bonuses.end() ? &it->second : nullptr;
  }

  bool applyMealEffect( Entity::Player& player, uint16_t statusId, uint16_t param, uint32_t duration )
  {
    auto pSelf = player.getAsPlayer();
    if( !pSelf )
      return false;

    auto pExisting = player.getStatusEffectById( statusId );
    auto pEffect = Sapphire::StatusEffect::make_StatusEffect( statusId, pSelf, pSelf, duration, 3000 );
    pEffect->setParam( param );
    const auto flag = statusId == ItemAction::WellFed ? Common::StatusEffectFlag::CanStatusOff : Common::StatusEffectFlag::RemoveOnDeath;
    pEffect->setFlag( static_cast< uint32_t >( Common::StatusEffectFlag::BuffCategory ) | static_cast< uint32_t >( flag ) );
    if( pExisting )
      player.replaceSingleStatusEffect( pExisting->getSlot(), pEffect );
    else
      player.addStatusEffect( pEffect );
    return player.getStatusEffectById( statusId ) == pEffect;
  }
}

ItemAction::ItemAction( Entity::CharaPtr source, uint32_t itemKey, uint16_t itemSourceSlot,
                        uint16_t itemSourceContainer, uint32_t requestId ) :
  Action( std::move( source ), itemKey, requestId ),
  m_itemKey( itemKey ),
  m_isHq( itemKey > HqItemOffset && itemKey < HqItemOffset * 2 ),
  m_itemSourceSlot( itemSourceSlot ),
  m_itemSourceContainer( itemSourceContainer )
{
  m_actionKind = Common::ActionKind::ACTION_KIND_ITEM;
  if( m_isHq )
    m_id -= HqItemOffset;
}

bool ItemAction::resolveSource( Entity::Player& player )
{
  auto matches = [ & ]( uint16_t bag, uint16_t slot ) {
    auto pItem = player.getItemAt( bag, slot );
    return pItem && pItem->getId() == m_id && pItem->isHq() == m_isHq && pItem->getStackSize();
  };

  if( m_itemSourceSlot != UINT16_MAX )
    return m_itemSourceContainer <= Common::Bag3 && matches( m_itemSourceContainer, m_itemSourceSlot );

  // A hotbar request can omit the slot. Never redirect a stale explicit slot.
  for( const auto& [ bag, slot ] : player.getSlotsOfItemsInInventory( m_id ) )
  {
    if( bag <= Common::Bag3 && matches( bag, slot ) )
    {
      m_itemSourceContainer = bag;
      m_itemSourceSlot = slot;
      return true;
    }
  }
  return false;
}

void ItemAction::consumeItem( Entity::Player& player )
{
  auto pItem = player.getItemAt( m_itemSourceContainer, m_itemSourceSlot );
  if( pItem->getStackSize() == 1 )
  {
    player.discardItem( m_itemSourceContainer, m_itemSourceSlot );
    return;
  }

  player.changeStack( pItem, pItem->getStackSize() - 1 );
  player.insertInventoryItem( static_cast< Common::InventoryType >( m_itemSourceContainer ), m_itemSourceSlot, pItem );
  player.writeItem( pItem );
}

void ItemAction::start()
{
  auto pPlayer = m_pSource->getAsPlayer();
  if( !pPlayer || !pPlayer->isAlive() || pPlayer->getCurrentAction() ||
      pPlayer->hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) ||
      pPlayer->hasStatusEffectByFlag( Common::StatusEffectFlag::LockControl ) )
    return;

  auto& exd = Common::Service< Data::ExdData >::ref();
  auto pItem = exd.getRow< Excel::Item >( m_id );
  if( !pItem || !pItem->data().Action || !resolveSource( *pPlayer ) )
    return;

  m_itemAction = exd.getRow< Excel::ItemAction >( pItem->data().Action );
  if( !m_itemAction || m_itemAction->data().CondPVPOnly )
    return;

  auto pAction = exd.getRow< Excel::Action >( m_itemAction->data().Action );
  if( !pAction )
    return;

  m_cooldownGroup = pAction->data().RecastGroup;
  m_recastTimeMs = pItem->data().RecastTime * ( m_isHq ? 900u : 1000u );
  if( m_cooldownGroup && pPlayer->getRecastGroup( m_cooldownGroup - 1 ) > 0.f )
    return;

  auto pZone = Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( pPlayer->getTerritoryId() );
  if( !pZone )
    return;

  m_resultId = pZone->getNextActionResultId();
  const auto action = m_itemAction->data().Action;
  if( ( action == Common::ItemActionTripleTriadCard || action == Common::ItemActionBarding ) && pItem->data().CastTime )
  {
    m_actionData = pAction;
    m_id = action;
    m_category = Common::ActionCategory::Item;
    m_castType = Common::CastType::SingleTarget;
    setTargetId( pPlayer->getId() );
    setPos( pPlayer->getPos() );
    setRot( pPlayer->getRot() );
    setCastTime( pItem->data().CastTime * 1000u );
    Action::start();
    return;
  }
  execute();
}

void ItemAction::execute()
{
  auto pPlayer = m_pSource->getAsPlayer();
  const auto action = m_itemAction->data().Action;
  switch( action )
  {
    case Common::ItemActionRecoverHp:
    case Common::ItemActionRecoverMp:
    case Common::ItemActionRecoverHpMp:
      handleRecovery( *pPlayer );
      break;

    case Common::ItemActionFood:
    case Common::ItemActionDrink:
    case Common::ItemActionMedicine:
      if( !handleBonus( *pPlayer ) )
        return;
      break;

    case Common::ItemActionVFX:
    case Common::ItemActionVFX2:
      handleVFXItem();
      break;

    case Common::ItemActionResetAttributes:
      if( std::none_of( pPlayer->getPhysicalBonus().begin(), pPlayer->getPhysicalBonus().end(),
                        []( uint8_t amount ) { return amount != 0; } ) )
        return;
      handleVFXItem();
      pPlayer->resetAttributes();
      break;

    case Common::ItemActionMount:
      if( pPlayer->hasMount( m_itemAction->data().Calcu0Arg[ 0 ] ) )
        return;
      handleMountItem();
      break;

    case 3292: // Thavnairian onion
    case 2634: // Reagan pepper
      if( !pPlayer->battleBuddy().feed( *pPlayer, m_id ) )
        return;
      break;

    case 851: // Gysahl Greens
      if( m_id != 4868 || !pPlayer->battleBuddy().summon( *pPlayer ) )
        return;
      break;

    case Common::ItemActionCompanion:
      handleCompanionItem();
      break;

    case Common::ItemActionBarding:
    case Common::ItemActionTripleTriadCard:
      handleCollectible( *pPlayer );
      return;

    case Common::ItemActionSong:
      if( !pPlayer->setOrchestrionRoll( m_itemAction->data().Calcu0Arg[ 0 ], true, m_itemKey ) )
      {
        return;
      }
      break;

    default:
      PlayerMgr::sendDebug( *pPlayer, "ItemAction type {0} not supported.", action );
      return;
  }

  consumeItem( *pPlayer );
  if( m_cooldownGroup && m_recastTimeMs )
  {
    pPlayer->setRecastGroup( m_cooldownGroup - 1, m_recastTimeMs / 1000.f );
    Network::Util::Packet::sendActorControlSelf( *pPlayer, pPlayer->getId(), Network::ActorControl::ActionStart,
                                                 m_actionKind, m_itemKey, m_recastTimeMs / 10 );
  }
}

void ItemAction::onStart()
{
  m_sourceUid = m_pSource->getAsPlayer()->getItemAt( m_itemSourceContainer, m_itemSourceSlot )->getUId();
}

void ItemAction::handleCollectible( Entity::Player& player )
{
  const auto item = player.getItemAt( m_itemSourceContainer, m_itemSourceSlot );
  const bool barding = m_itemAction->data().Action == Common::ItemActionBarding;
  if( !player.isAlive() || !item || item->getUId() != m_sourceUid || !item->getStackSize() ||
      ( barding && item->getStackSize() != 1 ) )
  {
    interrupt();
    return;
  }

  const auto key = m_itemAction->data().Calcu0Arg[ 0 ];
  auto result = makeEffectPacket1( player.getId(), player.getId(), m_id );
  result->setItemKey( m_itemKey );
  result->setRequestId( m_requestId );
  result->setResultId( m_resultId );
  result->setRotation( player.getRotUInt16() );
  const auto finish = [&player, result]
  {
    player.setLastActionTick( 0 );
    player.removeCondition( Common::PlayerCondition::Casting );
    server().queueForPlayers( player.getInRangePlayerIds( true ), result );
  };

  const auto claimed = player.commitChange( [&]( Db::Transaction& tx )
  {
    if( barding )
    {
      result->setDisplayType( Common::HideActionName );
      result->data().LockTime = 0.1f;
      result->addTargetEffect( { Common::TypeActionSpecific, 0, 0, 0, static_cast< int16_t >( key ) } );
      // The public effect precedes the private unlock and inventory changes.
      player.afterCommit( finish );
      if( !player.battleBuddy().learnBarding( player, tx, key ) )
      {
        return false;
      }
      return player.discardItem( m_itemSourceContainer, m_itemSourceSlot, Entity::Player::ItemRemoval::Consume );
    }

    if( !player.claimTripleTriadCard( tx, key ) )
    {
      return false;
    }
    consumeItem( player );
    player.afterCommit( finish );
    return true;
  } );
  if( !claimed )
  {
    interrupt();
  }
}

void ItemAction::handleRecovery( Entity::Player& player )
{
  const auto& data = m_itemAction->data();
  const auto* first = m_isHq ? data.HQCalcu0Arg : data.Calcu0Arg;
  const auto* second = m_isHq ? data.HQCalcu1Arg : data.Calcu1Arg;
  ActionResultBuilder results( m_pSource, data.Action, 1.f, m_resultId, m_requestId );
  results.setItemKey( m_itemKey );
  if( data.Action != Common::ItemActionRecoverMp )
    results.heal( m_pSource, m_pSource, recovery( player.getMaxHp(), first ), Common::CalcResultType::TypeRecoverHp );
  if( data.Action != Common::ItemActionRecoverHp )
  {
    const auto* args = data.Action == Common::ItemActionRecoverMp ? first : second;
    results.restoreMP( m_pSource, m_pSource, recovery( player.getMaxMp(), args ) );
  }
  results.sendActionResults( { m_pSource } );
}

bool ItemAction::handleBonus( Entity::Player& player )
{
  const auto& data = m_itemAction->data();
  const auto* args = m_isHq ? data.HQCalcu0Arg : data.Calcu0Arg;
  const auto statusId = args[ 0 ];
  if( ( statusId != WellFed && statusId != Medicated ) || !args[ 2 ] || !foodRow( args[ 1 ] ) )
    return false;

  const auto param = static_cast< uint16_t >( args[ 1 ] + ( m_isHq ? HqFoodOffset : 0 ) );
  auto pExisting = player.getStatusEffectById( statusId );
  auto duration = args[ 2 ] * 1000u;
  if( statusId == WellFed )
    duration += 60000u * World::FcBonuses::value( player, World::FcBonuses::FoodMinutes );
  if( statusId == WellFed && pExisting && pExisting->getParam() == param )
  {
    const auto expires = pExisting->getStartTimeMs() + pExisting->getDuration();
    const auto now = Common::Util::getTimeMs();
    if( expires > now )
      duration += static_cast< uint32_t >( std::min< uint64_t >( duration, expires - now ) );
  }

  if( !applyMealEffect( player, statusId, param, duration ) )
    return false;

  auto pPacket = makeEffectPacket1( player.getId(), player.getId(), data.Action );
  pPacket->setItemKey( m_itemKey );
  pPacket->setRequestId( m_requestId );
  pPacket->setResultId( m_resultId );
  Common::CalcResultParam effect{};
  effect.Type = Common::CalcResultType::TypeSetStatus;
  effect.Value = statusId;
  pPacket->addTargetEffect( effect );
  server().queueForPlayers( player.getInRangePlayerIds( true ), pPacket );
  Network::Util::Packet::sendBaseParams( player );
  Network::Util::Packet::sendHudParam( player );
  return true;
}

ItemAction::SavedMeal ItemAction::saveMeal( const Entity::Player& player )
{
  auto pEffect = player.getStatusEffectById( WellFed );
  if( !pEffect )
    return {};

  const auto now = Common::Util::getTimeMs();
  const auto start = pEffect->getStartTimeMs();
  const auto elapsed = now > start ? now - start : uint64_t{ 0 };
  const auto duration = pEffect->getDuration();
  if( elapsed >= duration )
    return {};

  return { pEffect->getParam(), duration - static_cast< uint32_t >( elapsed ) };
}

void ItemAction::restoreMeal( Entity::Player& player, SavedMeal meal )
{
  if( !meal.remainingMs || !meal.param )
    return;

  const auto base = meal.param % HqFoodOffset;
  if( !base || meal.param >= HqFoodOffset * 2 || !foodRow( static_cast< uint16_t >( base ) ) )
    return;

  // Login sends the initial stats and status list after the character is loaded.
  if( !player.hasStatusEffect( WellFed ) )
    applyMealEffect( player, WellFed, meal.param, meal.remainingMs );
}

void ItemAction::applyBonuses( Entity::Player& player )
{
  for( auto id : { WellFed, Medicated } )
  {
    auto pEffect = player.getStatusEffectById( id );
    if( !pEffect )
      continue;

    const auto param = pEffect->getParam();
    const auto* pRow = foodRow( param % HqFoodOffset );
    if( !pRow )
      continue;

    const bool hq = param >= HqFoodOffset;
    for( const auto& bonus : *pRow )
    {
      const auto index = bonus.param;
      if( !index || index >= player.m_bonusStats.size() )
        continue;

      auto value = hq ? bonus.hqValue : bonus.value;
      if( bonus.relative )
      {
        const auto base = player.m_baseStats[ index ] + player.m_bonusStats[ index ];
        value = std::min( hq ? bonus.hqLimit : bonus.limit, static_cast< int32_t >( base ) * value / 100 );
      }
      player.m_bonusStats[ index ] += value;
    }
  }
}

void ItemAction::handleVFXItem()
{
  Common::CalcResultParam effect{};
  if( m_itemAction->data().Action == Common::ItemActionResetAttributes )
    effect.Type = Common::CalcResultType::TypeCalcId;
  else
  {
    effect.Type = Common::CalcResultType::TypeCheckBarrier;
    effect.Value = m_itemAction->data().Calcu0Arg[ 0 ];
  }

  auto effectPacket = std::make_shared< EffectPacket >( getSourceChara()->getId(), getSourceChara()->getId(), getId() );
  effectPacket->data().ActionKind = m_actionKind;
  effectPacket->data().ActionKey = m_itemKey;
  effectPacket->setRequestId( m_requestId );
  effectPacket->setActionId( m_itemAction->data().Action );
  effectPacket->setDisplayType( Common::ActionEffectDisplayType::ShowItemName );
  effectPacket->addTargetEffect( effect, static_cast< uint64_t >( getSourceChara()->getId() ) );
  server().queueForPlayers( m_pSource->getInRangePlayerIds( true ), effectPacket );
}

void ItemAction::handleCompanionItem()
{
  auto player = getSourceChara()->getAsPlayer();

  player->unlockCompanion( m_itemAction->data().Calcu0Arg[ 0 ] );
}

void ItemAction::handleMountItem()
{
  auto player = getSourceChara()->getAsPlayer();

  player->unlockMount( m_itemAction->data().Calcu0Arg[ 0 ] );
}
