#include "Dungeon.h"
#include "InstanceContent.h"

#include <Actor/Player.h>
#include <Encounter/Encounter.h>
#include <Exd/ExdData.h>
#include <Inventory/UniqueItem.h>
#include <Manager/LootTableMgr.h>
#include <Network/PacketWrappers/LootPacket.h>
#include <Network/Util/PacketUtil.h>
#include <Random/RNGMgr.h>
#include <Service.h>
#include <Util/UtilMath.h>
#include <WorldServer.h>
#include <xiv_offline/OfflineParty.h>

#include <algorithm>
#include <atomic>

namespace Sapphire::World
{
  namespace
  {
    constexpr size_t MaxLootEntries = 16;
    constexpr uint32_t RollTimeSeconds = 300;
    constexpr uint64_t CofferFadeMs = 2300;

    float remainingSeconds( uint64_t deadline, uint64_t now )
    {
      return deadline > now ? static_cast< float >( deadline - now ) / 1000.f : 0.f;
    }

    enum class LootPermission : uint8_t
    {
      Need = 0,
      Greed = 1,
      Pass = 19
    };

    LootPermission getPermission( Entity::Player& player, uint32_t itemId )
    {
      auto& exd = Common::Service< Data::ExdData >::ref();
      auto pItem = exd.getRow< Excel::Item >( itemId );
      if( !pItem )
        return LootPermission::Pass;

      if( Inventory::uniqueItemConflict( player, itemId, pItem->data() ) )
        return LootPermission::Pass;

      auto pJobs = exd.getRow< Excel::ClassJobCategory >( pItem->data().CondClassJob );
      const auto job = static_cast< size_t >( player.getClass() );
      if( !pJobs || job >= std::size( pJobs->data().ClassJob ) || !pJobs->data().ClassJob[ job ] )
        return LootPermission::Greed;
      return LootPermission::Need;
    }
  }// namespace

  bool Dungeon::canRoll( const Entity::Player& player ) const
  {
    return player.getTerritoryId() == m_instance.getGuId() && m_instance.isPlayerBound( player.getId() ) &&
           !OfflineParty::isCompanion( player.getId() );
  }

  std::vector< Dungeon::LootRight > Dungeon::getLootRights( Entity::Player& player ) const
  {
    std::vector< LootRight > rights;
    if( !canRoll( player ) )
      return rights;

    for( const auto& drop : m_drops )
    {
      if( drop.owner.lock().get() != &player )
        continue;
      if( rights.size() >= MaxLootEntries )
        break;

      LootRight right{};
      right.TreasureId = drop.treasureId;
      right.Slot = drop.slot;
      right.ItemId = drop.item;
      right.Quantity = 1;
      right.Order = drop.order;
      right.TimeLimit = RollTimeSeconds;
      right.TotalTime = RollTimeSeconds;
      right.TimeLeft = remainingSeconds( drop.expiresAt, m_tickCount );
      right.Right = static_cast< uint8_t >( getPermission( player, drop.item ) );
      right.Valid = 1;
      rights.push_back( right );
    }
    return rights;
  }

  void Dungeon::sendLootRights( Entity::Player& player, uint32_t treasureId ) const
  {
    if( !player.isConnected() || m_drops.empty() )
      return;

    auto& server = Common::Service< WorldServer >::ref();
    for( const auto& right : getLootRights( player ) )
    {
      if( treasureId && right.TreasureId != treasureId )
        continue;
      auto pPacket = Network::Packets::makeZonePacket< LootRight >( player.getId() );
      pPacket->data() = right;
      server.queueForPlayer( player.getCharacterId(), pPacket );
    }
  }

  void Dungeon::sendLootResult( uint32_t treasureId, uint8_t slot, uint32_t winnerId, uint8_t roll ) const
  {
    using namespace Network::Packets::WorldPackets::Server;
    for( const auto& [ id, pPlayer ] : m_instance.getPlayers() )
    {
      if( !pPlayer || !pPlayer->isConnected() || !canRoll( *pPlayer ) )
        continue;

      auto pPacket = makeLootResult( id, treasureId, slot, winnerId, roll );
      Common::Service< WorldServer >::ref().queueForPlayer( pPlayer->getCharacterId(), pPacket );
    }
  }

  std::vector< Dungeon::Coffer > Dungeon::getCoffers( const Entity::Player& player ) const
  {
    std::vector< Coffer > coffers;
    if( !canRoll( player ) )
      return coffers;

    for( size_t i = 0; i < m_treasure.size(); ++i )
    {
      const auto& treasure = m_treasure[ i ];
      if( !treasure.id )
        continue;

      Coffer coffer{};
      coffer.Index = static_cast< uint8_t >( i );
      coffer.TreasureId = treasure.id;
      coffer.LayoutId = treasure.layoutId;
      coffer.BaseId = treasure.baseId;
      coffer.OwnerId = m_instance.getDirectorId();
      coffer.Level = 1;
      coffer.Unknown2 = 1;
      coffer.FadeOnOpen = 2;
      coffer.TimeLimit = RollTimeSeconds;
      // An unopened coffer counts down from creation but stays usable at zero.
      coffer.TimeLeft = remainingSeconds( treasure.createdAt + RollTimeSeconds * 1000, m_tickCount );
      coffer.Dir = Common::Util::floatToUInt16Rot( treasure.rotation );
      coffer.Pos[ 0 ] = Common::Util::floatToUInt16( treasure.position.x );
      coffer.Pos[ 1 ] = Common::Util::floatToUInt16( treasure.position.y );
      coffer.Pos[ 2 ] = Common::Util::floatToUInt16( treasure.position.z );
      if( treasure.opened )
      {
        for( const auto& drop : m_drops )
        {
          if( drop.treasureId != treasure.id )
            continue;
          coffer.Items[ drop.slot ] = drop.item;
          coffer.ItemCount = std::max< uint8_t >( coffer.ItemCount, drop.slot + 1 );
          coffer.TimeLeft = remainingSeconds( drop.expiresAt, m_tickCount );
        }
        if( !coffer.ItemCount )
          continue;
        coffer.Opened = 1;
        coffer.TotalTime = RollTimeSeconds;
      }
      coffers.push_back( coffer );
    }
    return coffers;
  }

  void Dungeon::sendCoffers( Entity::Player& player, uint32_t treasureId ) const
  {
    if( !player.isConnected() )
      return;

    for( const auto& coffer : getCoffers( player ) )
    {
      if( treasureId && coffer.TreasureId != treasureId )
        continue;

      // Coffers and event objects share the same slots on each client.
      const auto index = player.getNextObjSpawnIndexForActorId( coffer.TreasureId );
      if( !player.isObjSpawnIndexValid( index ) )
      {
        continue;
      }

      auto pPacket = Network::Packets::makeZonePacket< Coffer >( coffer.TreasureId, player.getId() );
      pPacket->data() = coffer;
      pPacket->data().Index = index;
      Common::Service< WorldServer >::ref().queueForPlayer( player.getCharacterId(), pPacket );
    }
  }

  void Dungeon::unlockTreasure()
  {
    for( auto& treasure : m_treasure )
    {
      if( treasure.id || ( !treasure.objective.empty() && !m_completed.count( treasure.objective ) ) ||
          ( !treasure.encounter.empty() &&
                           m_instance.getEncounter( treasure.encounter )->getStatus() != Encounter::EncounterStatus::SUCCESS ) )
        continue;

      // Keep selection keys unique when a player enters the same dungeon again.
      static std::atomic_uint32_t nextTreasureId{ 0 };
      treasure.id = ++nextTreasureId;
      treasure.createdAt = m_tickCount;
      for( const auto& [ id, pPlayer ] : m_instance.getPlayers() )
        if( pPlayer )
          sendCoffers( *pPlayer, treasure.id );
    }
  }

  bool Dungeon::openTreasure( Entity::Player& player, uint32_t treasureId )
  {
    using namespace Network::Packets::WorldPackets::Server;
    if( !treasureId || !canRoll( player ) || !player.isAlive() )
      return false;

    auto it = std::find_if( m_treasure.begin(), m_treasure.end(), [ treasureId ]( const Treasure& treasure ) {
      return treasure.id == treasureId;
    } );
    if( it == m_treasure.end() || it->opened || Common::Util::distance( player.getPos(), it->position ) > 7.f )
      return false;

    updateLoot( Common::Util::getTimeMs() );
    uint8_t slot = 0;
    if( it->directItem )
    {
      // Tam-Tara 2350008 opens without creating loot rights. Leave it usable if the bag is full.
      auto item = Common::Service< Data::ExdData >::ref().getRow< Excel::Item >( it->directItem );
      if( !item || Inventory::uniqueItemConflict( player, it->directItem, item->data() ) || !player.addItem( it->directItem ) )
        return false;
    }
    else
    {
      const auto results = Common::Service< Manager::LootTableMgr >::ref().rollLoot( it->table );
      size_t count = 0;
      for( const auto& item : results.items )
        count += item.quantity;
      if( count > MaxLootEntries )
        return false;
      const auto expiresAt = m_tickCount + RollTimeSeconds * 1000;
      for( const auto& item : results.items )
        for( uint32_t i = 0; i < item.quantity; ++i )
          m_drops.push_back( { treasureId, slot++, item.id, ++m_nextOrder, expiresAt, player.getAsPlayer() } );
    }
    it->opened = true;

    for( const auto& [ id, pPlayer ] : m_instance.getPlayers() )
    {
      if( !pPlayer || !pPlayer->isConnected() || !canRoll( *pPlayer ) )
        continue;

      // 3.3 sends the coffer contents once, then the player's per-slot rights,
      // then OpenTreasure sourced from the coffer itself.
      auto& server = Common::Service< WorldServer >::ref();
      if( slot )
      {
        for( const auto& coffer : getCoffers( *pPlayer ) )
          if( coffer.TreasureId == treasureId )
            server.queueForPlayer( pPlayer->getCharacterId(), makeLootItems( id, coffer ) );
        sendLootRights( *pPlayer, treasureId );
      }
      auto pPacket = Network::Packets::makeZonePacket< FFXIVIpcOpenTreasure >( treasureId, id );
      pPacket->data().TreasureId = treasureId;
      pPacket->data().TimeLeft = slot ? RollTimeSeconds : remainingSeconds( it->createdAt + RollTimeSeconds * 1000, m_tickCount );
      pPacket->data().TimeLimit = RollTimeSeconds;
      pPacket->data().TotalTime = slot ? RollTimeSeconds : 0;
      server.queueForPlayer( pPlayer->getCharacterId(), pPacket );
    }
    if( !slot )
      fadeTreasure( treasureId );
    return true;
  }

  void Dungeon::fadeTreasure( uint32_t treasureId )
  {
    using namespace Network::Packets::WorldPackets::Server;
    auto it = std::find_if( m_treasure.begin(), m_treasure.end(), [ treasureId ]( const Treasure& treasure ) {
      return treasure.id == treasureId;
    } );
    if( it == m_treasure.end() || it->removeAt )
    {
      return;
    }

    it->removeAt = m_tickCount + CofferFadeMs;
    for( const auto& [ id, pPlayer ] : m_instance.getPlayers() )
    {
      if( !pPlayer || !pPlayer->isConnected() || !canRoll( *pPlayer ) )
        continue;

      // The client looks up the coffer by the source actor in the segment header.
      auto pPacket = Network::Packets::makeZonePacket< FFXIVIpcTreasureFadeOut >( treasureId, id );
      Common::Service< WorldServer >::ref().queueForPlayer( pPlayer->getCharacterId(), pPacket );
    }
  }

  void Dungeon::finishLoot( uint32_t treasureId, uint8_t slot, uint32_t winnerId, uint8_t roll )
  {
    sendLootResult( treasureId, slot, winnerId, roll );
    if( std::none_of( m_drops.begin(), m_drops.end(), [ treasureId ]( const Drop& drop ) {
          return drop.treasureId == treasureId;
        } ) )
      fadeTreasure( treasureId );
  }

  void Dungeon::updateLoot( uint64_t tickCount )
  {
    m_tickCount = std::max( m_tickCount, tickCount );

    // Leave the slot occupied while the client plays the fade.
    for( auto& treasure : m_treasure )
    {
      if( !treasure.removeAt || m_tickCount < treasure.removeAt )
      {
        continue;
      }

      treasure.removeAt = 0;
      for( const auto& [ id, pPlayer ] : m_instance.getPlayers() )
      {
        if( pPlayer && pPlayer->getTerritoryId() == m_instance.getGuId() )
        {
          pPlayer->freeObjSpawnIndexForActorId( treasure.id );
        }
      }
    }

    // All items in a coffer have the same deadline. Opening another one never extends it.
    while( !m_drops.empty() && m_drops.front().expiresAt <= m_tickCount )
    {
      const auto& drop = m_drops.front();
      const auto treasureId = drop.treasureId;
      const auto slot = drop.slot;
      auto pOwner = drop.owner.lock();
      if( pOwner && canRoll( *pOwner ) )
      {
        const auto result = resolveLoot( *pOwner, treasureId, slot, std::nullopt );
        if( pOwner->isConnected() && !result.empty() )
          Network::Util::Packet::sendChat( *pOwner, Common::ChatType::SystemMessage, result );
      }
      // A departed player or failed inventory write cannot keep the window open.
      if( !m_drops.empty() && m_drops.front().treasureId == treasureId && m_drops.front().slot == slot )
      {
        m_drops.pop_front();
        finishLoot( treasureId, slot, 0 );
      }
    }
  }

  std::string Dungeon::vote( Entity::Player& player, const std::string& choice )
  {
    updateLoot( Common::Util::getTimeMs() );
    auto pending = std::find_if( m_drops.begin(), m_drops.end(), [ &player ]( const Drop& drop ) {
      return drop.owner.lock().get() == &player;
    } );
    if( !canRoll( player ) || pending == m_drops.end() )
      return "No treasure awaiting a roll.";

    const auto& drop = *pending;
    LootAction action;
    if( choice == "need" )
      action = LootAction::Need;
    else if( choice == "greed" )
      action = LootAction::Greed;
    else if( choice == "pass" )
      action = LootAction::Pass;
    else
    {
      auto pItem = Common::Service< Data::ExdData >::ref().getRow< Excel::Item >( drop.item );
      if( !pItem )
        return "Unknown treasure item.";
      const std::string item = pItem->getString( pItem->data().Text.SGL );
      return "Treasure (" + std::to_string( m_drops.size() ) + ") - " + item + ". Use !loot need, !loot greed or !loot pass.";
    }

    return resolveLoot( player, drop.treasureId, drop.slot, action );
  }

  std::string Dungeon::selectLoot( Entity::Player& player, uint32_t treasureId, uint32_t slot, uint8_t action )
  {
    updateLoot( Common::Util::getTimeMs() );
    const auto choice = static_cast< LootAction >( action );
    if( choice != LootAction::Need && choice != LootAction::Greed && choice != LootAction::Pass )
      return {};
    return resolveLoot( player, treasureId, slot, choice );
  }

  std::string Dungeon::resolveLoot( Entity::Player& player, uint32_t treasureId, uint32_t slot,
                                    std::optional< LootAction > choice )
  {
    // At expiry a non-voter comes after all explicit rolls but remains eligible if everyone else passed.
    const bool timeout = !choice;
    if( !canRoll( player ) )
      return {};

    const auto end = m_drops.begin() + std::min( MaxLootEntries, m_drops.size() );
    auto it = std::find_if( m_drops.begin(), end, [ treasureId, slot ]( const Drop& drop ) {
      return drop.treasureId == treasureId && drop.slot == slot;
    } );
    if( it == end || it->owner.lock().get() != &player )
      return {};

    auto& drop = *it;
    const auto itemId = drop.item;
    auto pItem = Common::Service< Data::ExdData >::ref().getRow< Excel::Item >( itemId );
    if( !pItem )
      return "Unknown treasure item.";
    const std::string item = pItem->getString( pItem->data().Text.SGL );
    const auto permission = getPermission( player, itemId );
    if( !timeout && choice != LootAction::Pass && permission == LootPermission::Pass )
      return "You already have this unique item.";
    if( choice == LootAction::Need && permission != LootPermission::Need )
      return "Your current job cannot roll Need on this item.";

    // Retrying a failed inventory write must not generate a different roll.
    if( !drop.playerRoll )
    {
      auto roll = Common::Service< Common::Random::RNGMgr >::ref().getRandGenerator< int >( 1, 99 );
      drop.playerRoll = roll.next();
      for( auto& pMember : OfflineParty::getLootCandidates( player, itemId ) )
      {
        const auto value = roll.next();
        if( value > drop.companionRoll )
        {
          drop.companionRoll = value;
          drop.winner = pMember;
        }
      }
    }
    const auto playerRoll = choice == LootAction::Need ? drop.playerRoll : 0;
    auto pWinner = drop.companionRoll > playerRoll ? drop.winner.lock() : nullptr;
    const auto best = pWinner ? drop.companionRoll : playerRoll;
    std::string result;
    if( pWinner )
    {
      if( !OfflineParty::grantLoot( player, pWinner->getId(), itemId ) )
        return timeout ? "Could not save companion gear." : "Could not save companion gear. The item is still pending.";
      result = pWinner->getName() + " won " + item;
    }
    else if( choice != LootAction::Pass && permission != LootPermission::Pass )
    {
      if( !player.addItem( itemId ) )
        return timeout ? "Could not receive " + item + ". Inventory full." : "Cannot receive treasure. Free up inventory space and try again.";
      result = "You won " + item;
    }
    else
      result = "Passed on " + item;

    if( best )
      result += " (Need " + std::to_string( best ) + ")";
    else if( choice == LootAction::Greed )
      result += " (Greed " + std::to_string( drop.playerRoll ) + ")";

    if( choice && player.isConnected() )
    {
      using namespace Network::Packets::WorldPackets::Server;
      auto pPacket = makeLootActionResult( player.getId(), treasureId, drop.slot, *choice, static_cast< uint8_t >( drop.playerRoll ) );
      Common::Service< WorldServer >::ref().queueForPlayer( player.getCharacterId(), pPacket );
    }

    const bool received = choice != LootAction::Pass && permission != LootPermission::Pass;
    const auto winnerId = pWinner ? pWinner->getId() : ( received ? player.getId() : 0 );
    const auto resolvedSlot = drop.slot;
    const uint8_t winningRoll = best ? best : choice == LootAction::Greed ? drop.playerRoll : 0;
    m_drops.erase( it );
    finishLoot( treasureId, resolvedSlot, winnerId, winningRoll );
    if( m_drops.size() >= MaxLootEntries || pItem->data().OnlyOne )
      sendLootRights( player );
    return result;
  }
}// namespace Sapphire::World
