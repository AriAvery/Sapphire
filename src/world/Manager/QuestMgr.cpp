#include <algorithm>
#include <Common.h>
#include <Exd/ExdData.h>
#include <Service.h>

#include "WorldServer.h"

#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Network/PacketContainer.h>

#include <Network/CommonActorControl.h>
#include "Network/GameConnection.h"
#include "Network/Util/PacketUtil.h"
#include "Network/PacketWrappers/QuestUpdatePacket.h"

#include <Manager/PlayerMgr.h>
#include "xiv_offline/OfflineRules.h"

#include "QuestMgr.h"
#include "Quest/BattleLeve.h"
#include "Quest/QuestRequirements.h"

#include "Actor/Player.h"
#include "Inventory/Crystal.h"
#include "Inventory/UniqueItem.h"
#include "Actor/BNpc.h"
#include "Manager/TerritoryMgr.h"
#include "Territory/Territory.h"

using namespace Sapphire::Common;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

Sapphire::World::QuestNotices::KillProgress Sapphire::World::QuestNotices::killProgress(
  const Quest& before, const Quest& after, uint32_t baseId, uint32_t nameId, uint32_t layoutId ) const
{
  // The sequence transition already checks off the last kill, even if the
  // script cleared its counters. Respect explicit notices on earlier kills.
  if( m_scripted || !baseId || before.getId() != m_questId || after.getId() != m_questId ||
      before.getSeq() != m_sequence || after.getSeq() != m_sequence )
    return {};

  auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::Quest >( 0x10000u | m_questId );
  if( !row )
    return {};
  const auto& sheet = row->data();
  KillProgress progress{};
  for( const auto& listener : sheet.EventListener )
  {
    if( listener.Sequence != m_sequence || listener.Listener != baseId ||
        ( listener.Event != Event::EventHandler::BattleReward && listener.Event != Event::EventHandler::Drop ) ||
        listener.Todo >= std::size( sheet.QuestTodo ) || ( m_reported & ( 1u << listener.Todo ) ) )
      continue;
    if( listener.ConditionType == 1 && listener.ConditionValue != nameId )
      continue;
    if( listener.ConditionType == 3 && listener.ConditionValue != layoutId )
      continue;
    const auto& todo = sheet.QuestTodo[ listener.Todo ];
    if( todo.TodoSequence != m_sequence || todo.CountableNum < 2 )
      continue;
    if( progress.total && progress.todo != listener.Todo )
      return {};
    progress.todo = listener.Todo;
    progress.total = todo.CountableNum;
  }
  if( !progress.total )
    return {};

  // Hunt counters are packed in four-bit fields. A drop can increment both
  // the journal and the inventory mirror. Only accept an unambiguous count.
  const auto previous = before.getQuestData();
  const auto current = after.getQuestData();
  // QuestRoute stores its counters in A-D. E and F hold encounter flags.
  for( size_t i = 0; i < 4; ++i )
  {
    for( int shift : { 0, 4 } )
    {
      const auto oldCount = ( previous.packed.vars[ i ] >> shift ) & 15;
      const auto count = ( current.packed.vars[ i ] >> shift ) & 15;
      if( count != oldCount + 1 || count > progress.total )
        continue;
      if( progress.count && progress.count != count )
        return {};
      progress.count = static_cast< uint8_t >( count );
    }
  }
  return progress;
}

uint32_t Sapphire::World::QuestNotices::advance( uint16_t questId, uint8_t sequence, const Excel::Quest& sheet )
{
  m_scripted = false;
  if( m_questId == questId && sequence == m_sequence )
    return 0;

  uint32_t completed = 0;
  if( m_questId == questId && m_sequence && sequence > m_sequence )
  {
    // A branch can skip sequences, and several objectives can share one.
    // Only the objectives from the sequence actually left are complete.
    for( size_t i = 0; i < std::size( sheet.QuestTodo ); ++i )
      if( sheet.QuestTodo[ i ].TodoSequence == m_sequence )
        completed |= 1u << i;
    completed &= ~m_reported;
  }
  reset( questId, sequence );
  return completed;
}

void QuestMgr::trackEnemy( uint16_t questId, const Entity::BNpcPtr& pEnemy )
{
  if( pEnemy && pEnemy->getTriggerOwnerId() )
    m_enemies.emplace( pEnemy->getTriggerOwnerId(), std::make_pair( questId, pEnemy ) );
}

void QuestMgr::clearEnemies( uint32_t owner, uint16_t questId )
{
  std::vector< Entity::BNpcPtr > enemies;
  auto [ it, end ] = m_enemies.equal_range( owner );
  while( it != end )
  {
    auto pEnemy = it->second.second.lock();
    if( pEnemy && questId && it->second.first != questId )
    {
      ++it;
      continue;
    }
    if( pEnemy && pEnemy->isAlive() && pEnemy->getTriggerOwnerId() == owner )
      enemies.push_back( pEnemy );
    it = m_enemies.erase( it );
  }

  for( auto& pEnemy : enemies )
  {
    auto pZone = Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( pEnemy->getTerritoryId() );
    if( pZone && pZone->getActiveBNpcByEntityId( pEnemy->getId() ) == pEnemy )
    {
      pEnemy->hateListClear();
      pZone->removeActor( pEnemy );
    }
  }
}

// Second Lives counts all six searches in AH. Only sites 1, 4 and 5 yield items.
// Rebuild their markers from the site bits on login too, since older saves
// used the site 4 marker for site 1 and could hide the last unsearched spot.
static void syncSecondLivesSearches( Sapphire::World::Quest& quest )
{
  if( quest.getId() != 914 || quest.getSeq() != 1 )
    return;

  const uint8_t site1 = quest.getBitFlag8( 1 ) ? 1 : 0;
  const uint8_t site4 = quest.getBitFlag8( 4 ) ? 1 : 0;
  const uint8_t site5 = quest.getBitFlag8( 5 ) ? 1 : 0;
  quest.setUI8AL( site1 );
  quest.setUI8BH( site4 );
  quest.setUI8BL( site5 );
  quest.setUI8CH( 0 );
  quest.setUI8DL( static_cast< uint8_t >( site1 + site4 + site5 ) );
}

void QuestMgr::onActiveQuestChanged( const Notifications::ActiveQuestChanged& event )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto& player = event.player;
  using Kind = Notifications::ActiveQuestChanged::Kind;
  if( event.kind == Kind::Removed || event.kind == Kind::Completed )
    clearEnemies( player.getId(), event.questId );
  else
    syncSecondLivesSearches( player.getQuestByIndex( event.slot ) );
  server.queueForPlayer( player.getCharacterId(), makeQuestUpdatePackets( event ) );
  // Completion sends the flag before refreshing tracking. Abandon has no flag.
  if( event.kind == Kind::Completed )
    return;
  if( event.kind != Kind::Updated )
    sendQuestTracker( player );
  BattleLeve::onQuestChanged( player, event.questId, false );
}

void QuestMgr::onCompleteQuest( Entity::Player& player, uint16_t questId )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto questFinishPacket = makeZonePacket< FFXIVIpcQuestFinish >( player.getId() );
  questFinishPacket->data().questId = questId;
  questFinishPacket->data().flag1 = 1;
  questFinishPacket->data().flag2 = 1;
  server.queueForPlayer( player.getCharacterId(), questFinishPacket );
  if( QuestRequirements::isPostmoogleQuest( questId ) )
  {
    sendDeliveryLevel( player );
  }
  sendQuestTracker( player );
  BattleLeve::onQuestChanged( player, questId, true );
}

// ClassLevel gates acceptance. The reward panel uses the quest's adjusted level.
static uint32_t questRewardLevel( const Excel::Quest& quest )
{
  return quest.ClassLevel + quest.QuestLevelOffset;
}

bool QuestMgr::giveQuestRewardItem( Entity::Player& player, uint32_t handler, const std::string& name )
{
  auto& exd = Common::Service< Data::ExdData >::ref();
  auto quest = exd.getRow< Excel::Quest >( handler );
  if( !quest || !player.isValidInventoryContainer( Bag0 ) )
    return false;

  for( const auto& def : quest->data().Define )
  {
    if( !def.Value || quest->getString( def.Name ) != name )
      continue;
    auto item = exd.getRow< Excel::Item >( def.Value );
    if( !item )
      return false;
    // A restart or a retried scene can reach an already collected unique piece.
    if( Inventory::uniqueItemConflict( player, def.Value, item->data() ) )
      return true;
    if( !player.canReceiveItems( { { def.Value, 1 } } ) )
    {
      PlayerMgr::sendServerNotice( player, "Make room in your inventory and try again." );
      return false;
    }
    return player.addItem( def.Value, 1 ) != nullptr;
  }
  return false;
}

bool QuestMgr::prepareQuestRewards( Entity::Player& player, uint16_t questId, uint32_t optionalChoice,
                                    std::map< uint32_t, uint32_t >& items )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto questInfo = exdData.getRow< Excel::Quest >( static_cast< uint32_t >( Event::EventHandler::EventHandlerType::Quest ) << 16 | questId );
  if( !questInfo || !exdData.getRow< Excel::ParamGrow >( questRewardLevel( questInfo->data() ) ) )
    return false;

  items.clear();
  const auto& reward = questInfo->data().Reward;
  for( size_t i = 0; i < std::size( reward.Item ); ++i )
  {
    if( reward.Item[ i ] && reward.ItemNum[ i ] )
      items[ reward.Item[ i ] ] += reward.ItemNum[ i ];
  }
  // Alberic hands over the armet with the final rewards. Also recover missing
  // pieces for saves that passed a pickup before the routes awarded armor.
  switch( 65536u + questId )
  {
    case 65768: case 66588: case 66594: case 66601: case 66606:
    case 66613: case 66618: case 66625: case 66630: case 66636:
      if( auto active = player.getQuest( questId ); !active || active->getSeq() != 255 )
        break;
      for( const auto& def : questInfo->data().Define )
      {
        if( !def.Value )
          continue;
        const std::string key = questInfo->getString( def.Name );
        if( key != "RITEM0" && key != "RITEM1" && key != "RITEM2" && key != "RITEM3" )
          continue;
        auto item = exdData.getRow< Excel::Item >( def.Value );
        if( !item || !player.isValidInventoryContainer( Bag0 ) )
          return false;
        if( !Inventory::uniqueItemConflict( player, def.Value, item->data() ) )
          items.emplace( def.Value, 1 );
      }
      break;
  }
  // Quest.CrystalType already holds Item IDs, not the one-based CrystalType enum.
  for( size_t i = 0; i < std::size( reward.CrystalType ); ++i )
  {
    if( Inventory::isCrystal( reward.CrystalType[ i ] ) && reward.CrystalNum[ i ] )
      items[ reward.CrystalType[ i ] ] += reward.CrystalNum[ i ];
  }
  for( size_t i = 0; i < std::size( reward.OptionalItem ); ++i )
  {
    if( optionalChoice && reward.OptionalItem[ i ] == optionalChoice )
    {
      items[ optionalChoice ] += reward.OptionalItemNum[ i ];
      break;
    }
  }
  if( !player.canReceiveItems( items ) )
  {
    PlayerMgr::sendServerNotice( player, "Make room in your inventory and try turning in the quest again." );
    return false;
  }
  return true;
}

bool QuestMgr::giveQuestRewards( Entity::Player& player, uint16_t questId, uint32_t optionalChoice )
{
  auto& playerMgr = Common::Service< World::Manager::PlayerMgr >::ref();
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto questInfo = exdData.getRow< Excel::Quest >( static_cast< uint32_t >( Event::EventHandler::EventHandlerType::Quest ) << 16 | questId );

  if( !questInfo )
    return false;

  auto paramGrowth = exdData.getRow< Excel::ParamGrow >( questRewardLevel( questInfo->data() ) );
  if( !paramGrowth )
    return false;

  const auto& growth = paramGrowth->data();
  const auto exp = static_cast< uint32_t >( uint64_t( questInfo->data().Reward.ExpBonus ) *
                                             growth.BaseExp * growth.EventExpRate / 100 );
  const auto& rules = World::OfflineRules::get();
  const auto gilReward = World::OfflineRules::scale( questInfo->data().Reward.Gil, rules.questGil );

  std::map< uint32_t, uint32_t > items;
  if( !prepareQuestRewards( player, questId, optionalChoice, items ) )
    return false;

  for( const auto& [ id, count ] : items )
  {
    auto remaining = count;
    const auto capacity = exdData.getRow< Excel::Item >( id )->data().StackMax;
    while( remaining )
    {
      const auto quantity = std::min< uint32_t >( remaining, capacity );
      if( !player.addItem( id, quantity ) )
        return false;
      remaining -= quantity;
    }
  }

  if( exp > 0 )
  {
    playerMgr.onGainExp( player, World::OfflineRules::scale( exp, rules.questExp ) );
  }

  if( gilReward > 0 )
    player.addCurrency( CurrencyType::Gil, gilReward );

  return true;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////

void QuestMgr::sendQuestTracker( Entity::Player& player )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto trackerPacket = makeZonePacket< FFXIVIpcQuestTracker >( player.getId() );

  for( int32_t ii = 0; ii < 5; ii++ )
  {
    auto tracked = player.getQuestTracking( ii );
    if( tracked >= 0 && tracked < static_cast< int16_t >( player.getQuestArrayRef().size() ) &&
        player.getQuestByIndex( static_cast< uint8_t >( tracked ) ).getId() )
    {
      trackerPacket->data().entry[ ii ].active = 1;
      trackerPacket->data().entry[ ii ].questIndex = static_cast< uint8_t >( tracked );
    }
  }
  server.queueForPlayer( player.getCharacterId(), trackerPacket );
}

// Older hunts let surplus kills exceed a journal target. Only repair the
// active hunt, since other steps reuse the same fields for unrelated goals.
static void recoverHuntCounters( Sapphire::World::Quest& quest )
{
  const auto handler = 65536u + quest.getId();
  const auto seq = quest.getSeq();
  if( ( ( handler == 65557 || handler == 65558 ) && seq == 2 ) || // Way of the Archer / Conjurer
      ( handler == 65755 && seq == 1 ) ) // My First Bow
  {
    quest.setUI8AL( std::min< uint8_t >( quest.getUI8AL(), 3 ) );
    quest.setUI8BH( std::min< uint8_t >( quest.getUI8BH(), 3 ) );
    quest.setUI8BL( std::min< uint8_t >( quest.getUI8BL(), 3 ) );
    if( quest.getUI8AL() == 3 && quest.getUI8BH() == 3 && quest.getUI8BL() == 3 )
    {
      if( handler == 65558 )
        quest = Sapphire::World::Quest( quest.getId(), 255, quest.getFlags() );
      else
      {
        if( handler == 65755 )
        {
          quest.setUI8AL( 0 );
          quest.setUI8BH( 0 );
          quest.setUI8BL( 0 );
        }
        quest.setSeq( 255 );
      }
    }
  }
  else if( ( handler == 65582 && seq == 3 ) || // A Matter of Perspective
           ( ( handler == 65603 || handler == 65670 ) && seq == 4 ) ) // School of Hard Nocks / Training with Leih
  {
    quest.setUI8AL( std::min< uint8_t >( quest.getUI8AL(), 8 ) );
    quest.setUI8BH( std::min< uint8_t >( quest.getUI8BH(), 8 ) );
    if( quest.getUI8AL() == 8 && quest.getUI8BH() == 8 )
    {
      if( handler == 65603 )
      {
        quest.setUI8AL( 0 );
        quest.setUI8BH( 0 );
      }
      quest.setSeq( handler == 65582 ? 255 : 5 );
    }
  }
  else if( handler == 66539 && seq == 1 ) // Dressed for Conquest
  {
    quest.setUI8BL( std::min< uint8_t >( quest.getUI8BL(), 3 ) );
    quest.setUI8CH( std::min< uint8_t >( quest.getUI8CH(), 3 ) );
    if( quest.getUI8BL() == 3 && quest.getUI8CH() == 3 )
    {
      quest.setUI8BH( 3 );
      quest.setUI8AH( 0 );
      quest.setSeq( 2 );
    }
  }
  else if( handler == 66582 && seq == 1 ) // Setting the Stage
  {
    quest.setUI8BH( std::min< uint8_t >( quest.getUI8BH(), 3 ) );
    quest.setUI8AL( std::min< uint8_t >( quest.getUI8AL(), 3 ) );
    if( quest.getUI8BH() == 3 && quest.getUI8AL() == 3 )
    {
      quest.setUI8BH( 0 );
      quest.setUI8AL( 0 );
      quest.setSeq( 255 );
    }
  }
  else if( handler == 65843 && seq == 1 ) // Out of House and Home
  {
    // Old saves spawned three enemies but required four kills, while the 3.3
    // journal only checks AL >= 3. Leave partial progress intact for a retry.
    if( quest.getUI8AL() >= 3 )
      quest = Sapphire::World::Quest( quest.getId(), 255, quest.getFlags() );
    else
    {
      quest.setBitFlag8( 1, false );
      quest.setUI8BH( 1 );
      // Older two-kill saves recorded the count but not which of the pair died.
      if( quest.getUI8AL() == 2 && !quest.getBitFlag16( 1 ) && !quest.getBitFlag16( 2 ) )
        quest.setBitFlag16( 1, true );
    }
  }
}

// The original routes asked for every alternative, even after the 3.3
// client stopped offering them. Advance only when the saved sites prove
// the corrected stage is complete, exactly as QuestRoute::advance would.
static void recoverCompletedSearches( Sapphire::World::Quest& quest )
{
  const auto handler = 65536u + quest.getId();
  const auto sites = quest.getUI8F();
  if( handler == 65860 && ( quest.getSeq() == 1 || quest.getSeq() == 255 ) ) // Disorderly Conduct
  {
    // Existing saves recorded one order regardless of the actual number collected.
    uint8_t orders = 0;
    for( uint8_t bit = 1; bit <= 4; ++bit )
      orders += quest.getBitFlag8( bit );
    if( quest.getSeq() == 255 || orders == 4 )
    {
      orders = 4;
      quest.setSeq( 255 );
    }
    quest.setUI8AL( orders );
    quest.setUI8BH( orders );
  }
  else if( handler == 66272 && quest.getSeq() == 1 ) // Buried Truth
  {
    const auto oblong = sites & 0x3c;
    if( !( sites & 0xc0 ) || !( oblong & ( oblong - 1 ) ) )
      return;

    quest = Sapphire::World::Quest( quest.getId(), 255, quest.getFlags() );
    quest.setUI8BH( 2 );
    quest.setUI8BL( 1 );
  }
  else if( handler >= 65783 && handler <= 65785 ) // The Gift of Joy
  {
    if( quest.getSeq() == 1 && ( sites & 0xf0 ) )
    {
      quest = Sapphire::World::Quest( quest.getId(), 2, quest.getFlags() );
      quest.setUI8BH( 1 );
      quest.setUI8BL( 1 );
    }
    else if( quest.getSeq() == 3 && ( sites & 0xe0 ) )
      quest = Sapphire::World::Quest( quest.getId(), 255, quest.getFlags() );
  }
  else if( handler == 66607 && quest.getSeq() == 1 && quest.getUI8BH() == 0 ) // Fatal Seduction
  {
    // The 3.3 client requires the flute (BH 1) on sequence 1, but old saves recorded zero.
    quest.setUI8BH( 1 );
  }
}

void QuestMgr::sendDeliveryLevel( Entity::Player& player )
{
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), Network::ActorControl::SetDeliveryLevel,
                                               QuestRequirements::deliveryLevel( player ) );
}

void QuestMgr::sendQuestsInfo( Entity::Player &player )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto activeQuestListPacket = makeZonePacket< FFXIVIpcQuests >( player.getId() );

  auto& quests = player.getQuestArrayRef();
  for( int32_t i = 0; i < 30; i++ )
  {
    if( quests[ i ].getId() != 0 )
    {
      syncSecondLivesSearches( quests[ i ] );
      recoverHuntCounters( quests[ i ] );
      recoverCompletedSearches( quests[ i ] );
      activeQuestListPacket->data().activeQuests[ i ] = quests[ i ].getClientQuestData();
    }
  }

  server.queueForPlayer( player.getCharacterId(), activeQuestListPacket );

  auto questCompleteFlags = player.getQuestCompleteFlags();
  auto completeQuestListPacket = makeZonePacket< FFXIVIpcQuestCompleteList >( player.getId() );
  memcpy( completeQuestListPacket->data().questCompleteMask, questCompleteFlags.data(), questCompleteFlags.size() );
  server.queueForPlayer( player.getCharacterId(), completeQuestListPacket );
  sendDeliveryLevel( player );
  BattleLeve::sendJournal( player );

  sendQuestTracker( player );
}

uint16_t QuestMgr::getItemIcon(uint32_t itemId)
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto eventItem = exdData.getRow< Excel::EventItem >( itemId );
  if( !eventItem )
    return 0;
  
  return eventItem->_data.Icon;
}
