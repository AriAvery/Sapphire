#include <Network/CommonActorControl.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Exd/ExdData.h>
#include <Service.h>

#include "Manager/QuestMgr.h"
#include "Manager/PlayerMgr.h"
#include "Network/Util/PacketUtil.h"
#include "Quest/QuestRewards.h"
#include "Quest/Relic.h"

#include "Player.h"
#include "PlayerChange.h"
#include "WorldServer.h"

using namespace Sapphire;
using namespace Sapphire::Common;
using namespace Sapphire::Entity;
using namespace Sapphire::World;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

void Player::updateCycleTimes( uint32_t now, bool login )
{
  if( !login && ( !m_nextCycleReset || now < m_nextCycleReset ) )
  {
    return;
  }

  auto& exd = Service< Data::ExdData >::ref();
  CycleTimes current{};
  uint64_t nextReset = UINT64_MAX;
  for( size_t i = 0; i < current.size(); ++i )
  {
    const auto row = exd.getRow< Excel::CycleTime >( i + 1 );
    if( !row || !row->data().Cycle || now < row->data().FirstCycleOffset )
    {
      Logger::error( "Invalid CycleTime row {}", i + 1 );
      m_nextCycleReset = static_cast< uint64_t >( now ) + 60;
      return;
    }

    const auto elapsed = now - row->data().FirstCycleOffset;
    const auto period = row->data().Cycle;
    current[ i ] = static_cast< uint16_t >( elapsed / period );
    nextReset = std::min( nextReset, static_cast< uint64_t >( now ) + period - elapsed % period );
  }

  using namespace Sapphire::Network::ActorControl;
  enum Cycle : size_t
  {
    AppraiserDay = 4
  };
  for( size_t i = 0; i < current.size(); ++i )
  {
    if( !login && m_cycleTimes[ i ] == current[ i ] )
    {
      continue;
    }
    const auto key = i + 1;
    if( !login )
    {
      Network::Util::Packet::sendActorControlSelf( *this, getId(), SetCycleTimes, key, current[ i ] );
    }
    if( key == AppraiserDay )
    {
      // Use the same seed for everyone until the next appraiser reset.
      const auto seed = static_cast< uint8_t >( current[ i ] );
      Network::Util::Packet::sendActorControlSelf( *this, getId(), SetMasterpieceSupplyDutySeed, seed );
    }
  }
  m_cycleTimes = current;
  m_nextCycleReset = nextReset;
}

DutyProgress& Player::getDutyProgress()
{
  return m_dutyProgress;
}

uint8_t Player::tribalRank( uint8_t tribe )
{
  if( !TribalJournal::supported( tribe ) )
    return 0;
  if( isQuestCompleted( TribalJournal::friendsForever ) )
    return TribalJournal::alliedRank;
  auto first = TribalJournal::firstStory[ tribe - 1 ];
  for( uint8_t rank = TribalJournal::maxRank( tribe ); rank; --rank )
    if( isQuestCompleted( first + rank - 1 ) )
      return rank;
  return 0;
}

void Player::finishQuest( uint16_t questId, uint32_t optionalChoice )
{
  // Guild introductions can finish in their offer scene without occupying a journal slot.
  const bool active = hasQuest( questId );
  if( !active )
  {
    if( isQuestCompleted( questId ) )
      return;
    // Daily turn-ins have no permanent completion bit to reject a replay.
    auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::Quest >( 65536u + questId );
    if( 65536u + questId == TribalJournal::morbidMotivation ||
        ( row && TribalJournal::supported( row->data().BeastTribe ) && row->data().RepeatCycle == 1 ) )
      return;
  }

  auto& questMgr = Common::Service< Manager::QuestMgr >::ref();
  if( !commitChange( [&]( Db::Transaction& )
  {
    // The slot and completion bit must be committed with inventory, gil and EXP.
    m_change->remember( m_classArray );
    m_change->remember( m_expArray );
    if( !questMgr.giveQuestRewards( *this, questId, optionalChoice ) )
      return false;

    m_change->remember( m_questCompleteFlags );
    m_change->remember( m_unlocks );
    if( active )
    {
      m_change->remember( m_quests[ getQuestIndex( questId ) ] );
      m_change->remember( m_questTracking );
      m_change->remember( m_tribalJournal );
      removeQuest( questId, true );
    }
    else
      updateQuestsCompleted( questId );
    if( m_characterId )
    {
      updateDbChara();
      updateDbClass();
    }
    return true;
  } ) )
    return;
  questMgr.onCompleteQuest( *this, questId );
  Common::Service< WorldServer >::ref().playerEvents().questCompleted.publish( { *this, questId } );
}

void Player::unfinishQuest( uint16_t questId )
{
  removeQuestsCompleted( questId );
  auto& questMgr = Common::Service< Manager::QuestMgr >::ref();
  questMgr.sendQuestsInfo( *this );
}

void Player::removeQuest( uint16_t questId, bool completing )
{
  int8_t idx = getQuestIndex( questId );

  if( idx == -1 )
  {
    Logger::error( "QuestId#{0} not found in active quest list!", questId );
    return;
  }

  auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::Quest >( 65536u + questId );
  const auto tribe = row ? row->data().BeastTribe : 0;
  const bool tribal = TribalJournal::supported( tribe );
  const bool morbid = 65536u + questId == TribalJournal::morbidMotivation;
  const bool daily = morbid || ( tribal && row->data().RepeatCycle == 1 );
  if( morbid )
  {
    if( completing )
    {
      m_tribalJournal.morbidTurnInDay = TribalJournal::today();
      saveTribalJournal();
    }
  }
  else if( daily )
  {
    if( completing )
    {
      auto award = static_cast< uint16_t >( row->data().Reward.BeastReputationValueNum );
      if( !award && tribe == 5 )
        award = TribalJournal::ixalAward( questId, row->data().BeastReputationRank );
      m_tribalJournal.credit( tribe, tribalRank( tribe ), award );
    }
    else
      m_tribalJournal.abandon( questId );
    saveTribalJournal();
  }
  else if( tribal && completing )
  {
    m_tribalJournal.reputation[ tribe - 1 ] = 0;
    saveTribalJournal();
  }

  m_quests[ idx ] = World::Quest();
  removeQuestTracking( idx );
  deleteDbQuest( questId );

  // The completion notification builds the map from the final journal and
  // unlocks. In 3.3 that batch precedes the empty slot, finish and tracker.
  if( completing && !daily )
    updateQuestsCompleted( questId );
  if( daily )
  {
    Network::Util::Packet::sendDailyQuests( *this );
    // A daily clears its journal slot without setting a permanent quest bit.
    if( completing )
      Common::Service< WorldServer >::ref().playerEvents().questCompletionUpdated.publish( { *this, questId, true } );
  }
  if( completing && m_characterId && questId == static_cast< uint16_t >( TribalJournal::friendsForever ) )
    Manager::PlayerMgr::sendServerNotice( *this, "You are now Allied with all five tribes." );
  else if( tribal && completing && m_characterId )
  {
    const auto rank = tribalRank( tribe );
    if( rank != TribalJournal::alliedRank )
      Manager::PlayerMgr::sendServerNotice( *this, "Tribal rank {}. Reputation {}/{}.",
        rank, m_tribalJournal.reputation[ tribe - 1 ], TribalJournal::thresholds[ rank ] );
  }

  afterCommit( [this, questId, idx, completing]
  {
    Common::Service< WorldServer >::ref().playerEvents().activeQuestChanged.publish(
      { *this, questId, static_cast< uint8_t >( idx ), completing ? Notifications::ActiveQuestChanged::Kind::Completed
                                                               : Notifications::ActiveQuestChanged::Kind::Removed } );
  } );

}

void Player::removeQuestTracking( int8_t idx )
{
  m_questTracking.remove( idx );
}

bool Player::hasQuest( uint32_t questId )
{
  return ( getQuestIndex( static_cast< uint16_t >( questId ) ) > -1 );
}

int8_t Player::getQuestIndex( uint16_t questId )
{
  if( !questId )
    return -1;

  for( size_t pos = 0; pos < m_quests.size(); ++pos )
  {
    if( m_quests[ pos ].getId() == questId )
      return static_cast< int8_t >( pos );
  }
  return -1;
}

void Player::updateQuest( const World::Quest& quest )
{
  if( !quest.getId() )
    return;

  if( hasQuest( quest.getId() ) )
  {
    uint8_t index = getQuestIndex( quest.getId() );
    m_quests[ index ] = quest;
    m_dutyProgress.onQuest( *this, quest );
    Common::Service< WorldServer >::ref().playerEvents().activeQuestChanged.publish(
      { *this, quest.getId(), index, Notifications::ActiveQuestChanged::Kind::Updated } );
  }
  else if( quest.getSeq() != 0 )
    addQuest( quest );
}

bool Player::addQuest( const World::Quest& quest )
{
  if( !quest.getId() || !quest.getSeq() || hasQuest( quest.getId() ) )
    return false;

  int8_t idx = getFreeQuestSlot();

  if( idx == -1 )
  {
    Logger::error( "No free slot for additional quests" );
    return false;
  }

  const auto fullId = 65536u + quest.getId();
  if( Relic::isQuest( fullId ) && !Relic::eligible( *this, fullId ) )
    return false;
  auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::Quest >( fullId );
  const bool daily = row && TribalJournal::supported( row->data().BeastTribe ) && row->data().RepeatCycle == 1;
  if( row && TribalJournal::supported( row->data().BeastTribe ) )
  {
    const auto& data = row->data();
    if( !m_tribalJournal.eligible( data.BeastTribe, tribalRank( data.BeastTribe ), data.BeastReputationRank, daily ) )
      return false;
    if( daily && !m_tribalJournal.accept( quest.getId(), TribalJournal::today() ) )
      return false;
  }

  m_quests[ idx ] = quest;
  if( daily )
  {
    saveTribalJournal();
    Network::Util::Packet::sendDailyQuests( *this );
  }

  m_dutyProgress.onQuest( *this, quest );
  insertDbQuest( quest, idx );
  addQuestTracking( idx );

  Common::Service< WorldServer >::ref().playerEvents().activeQuestChanged.publish(
    { *this, quest.getId(), static_cast< uint8_t >( idx ), Notifications::ActiveQuestChanged::Kind::Added } );

  return true;
}

std::optional< World::Quest > Player::getQuest( uint32_t questId )
{
  if( !hasQuest( questId ) )
    return std::nullopt;

  auto idx = getQuestIndex( questId );

  auto quest = getQuestByIndex( idx );
  return { quest };
}

int8_t Player::getFreeQuestSlot()
{
  int8_t result = -1;
  for( int8_t idx = 0; idx < 30; idx++ )
    if( m_quests[ idx ].getId() == 0 )
    {
      result = idx;
      break;
    }

  return result;
}

void Player::addQuestTracking( uint8_t idx )
{
  if( idx < m_quests.size() && m_quests[ idx ].getId() )
    m_questTracking.add( idx );
}

void Player::updateQuestsCompleted( uint32_t questId )
{
  const size_t index = static_cast< uint16_t >( questId ) / 8;
  uint8_t bitIndex = static_cast< uint8_t >( questId % 8 );
  if( index >= m_questCompleteFlags.size() )
    return;

  uint8_t value = static_cast< uint8_t >( 0x80 >> bitIndex );

  m_questCompleteFlags[ index ] |= value;

  const auto eventId = static_cast< uint32_t >( Event::EventHandler::EventHandlerType::Quest ) << 16 |
                       static_cast< uint16_t >( questId );
  if( auto pQuest = Common::Service< Data::ExdData >::ref().getRow< Excel::Quest >( eventId ) )
  {
    for( auto flag : World::QuestRewards::getUnlocks( pQuest->data().Reward ) )
    {
      if( !hasReward( flag ) )
        setRewardFlag( flag );
    }
  }

  Common::Service< WorldServer >::ref().playerEvents().questCompletionUpdated.publish( { *this, questId, true } );
}

bool Player::isQuestCompleted( uint32_t questId )
{
  // Callers pass both short quest ids and full quest event ids.
  const size_t index = static_cast< uint16_t >( questId ) / 8;
  if( index >= m_questCompleteFlags.size() )
    return false;

  uint8_t bitIndex = ( questId ) % 8;

  uint8_t value = 0x80 >> bitIndex;

  return m_questCompleteFlags[ index ] & value;
} 

void Player::removeQuestsCompleted( uint32_t questId )
{
  const size_t index = static_cast< uint16_t >( questId ) / 8;
  if( index >= m_questCompleteFlags.size() )
    return;

  uint8_t bitIndex = ( questId ) % 8;

  uint8_t value = 0x80 >> bitIndex;

  m_questCompleteFlags[ index ] &= static_cast< uint8_t >( ~value );

  Common::Service< WorldServer >::ref().playerEvents().questCompletionUpdated.publish( { *this, questId, false } );
}

World::Quest& Player::getQuestByIndex( uint16_t index )
{
  return m_quests[ index ];
}

std::array< World::Quest, 30 >& Player::getQuestArrayRef()
{
  return m_quests;
}

int16_t Player::getQuestTracking( uint8_t index ) const
{
  if( index >= 5 )
    return -1;
  
  return m_questTracking.visible[ index ];
}

Player::QuestComplete& Player::getQuestCompleteFlags()
{
  return m_questCompleteFlags;
}

uint16_t Player::getQuestItemIcon( uint32_t itemId )
{
  auto& questMgr = Common::Service< Manager::QuestMgr >::ref();

  return questMgr.getItemIcon( itemId );
}





