#include "DutyProgress.h"
#include <Quest/Relic.h>
#include <Quest/ZodiacDuty.h>

#include <Exd/ExdData.h>
#include <Service.h>
#include <Logging/Logger.h>
#include <Network/CommonActorControl.h>
#include <fstream>
#include <nlohmann/json.hpp>

#include "Actor/Player.h"
#include "Network/Util/PacketUtil.h"

using namespace Sapphire;
using namespace Sapphire::World;

namespace
{
  // Only offer the next guildhest when it has a playable route.
  constexpr uint32_t firstGuildhest = 10001;
  constexpr uint32_t lastGuildhestInChain = 10014;

  struct DutyQuest {
    uint16_t questId;
    uint32_t contentId;
    uint8_t unlockSeq;
    uint8_t clearSeq;
    uint32_t exitPopRange;
  };

  const std::vector< DutyQuest >& dutyQuests()
  {
    static const auto quests = [] {
      std::vector< DutyQuest > entries;
      try
      {
        std::ifstream input( "data/dutyQuests.json" );
        if( !input )
        {
          Logger::error( "Cannot open data/dutyQuests.json. Quest duty unlocks are unavailable." );
          return entries;
        }
        for( const auto& row : nlohmann::json::parse( input ) )
        {
          const auto questId = row.at( "questId" ).get< uint32_t >();
          entries.push_back( { static_cast< uint16_t >( questId ), row.at( "instanceContentId" ).get< uint32_t >(),
                               row.at( "unlockSeq" ).get< uint8_t >(), row.at( "clearSeq" ).get< uint8_t >(),
                               row.value( "exitPopRange", 0u ) } );
        }
      } catch( const nlohmann::json::exception& e )
      {
        Logger::error( "Cannot load data/dutyQuests.json: {}", e.what() );
        entries.clear();
      }
      return entries;
    }();
    return quests;
  }

  // Primal Focus and The Gift of the Archmagus need three distinct clears
  // during the current quest. Lifetime clear flags cannot supply these items.
  void creditDutyItem( Entity::Player& player, uint32_t contentId )
  {
    struct Collection
    {
      uint16_t quest;
      uint32_t first, second, third;
    };
    constexpr Collection collections[] = {
      { 66845 - 65536, 20010, 20009, 20008 },
      { 66034 - 65536, 30001, 30011, 30020 }
    };
    for( const auto& entry : collections )
    {
      if( contentId != entry.first && contentId != entry.second && contentId != entry.third )
        continue;
      auto quest = player.getQuest( entry.quest );
      if( !quest || quest->getSeq() != 1 )
        continue;

      if( contentId == entry.first && !quest->getUI8CH() )
        quest->setUI8CH( 1 );
      else if( contentId == entry.second && !quest->getUI8CL() )
        quest->setUI8CL( 1 );
      else if( contentId == entry.third && !quest->getUI8DH() )
        quest->setUI8DH( 1 );
      else
        continue;

      if( quest->getUI8CH() && quest->getUI8CL() && quest->getUI8DH() )
      {
        quest->setUI8A( 0 );
        quest->setUI8BH( 1 );
        quest->setUI8BL( 1 );
        quest->setUI8C( 0 );
        quest->setUI8CH( 1 );
        quest->setUI8D( 0 );
        quest->setSeq( 255 );
      }
      else if( entry.quest == 66845 - 65536 )
      {
        // Primal Focus checks separate journal flags for its three objectives.
        quest->setUI8BL( quest->getUI8CH() );
        quest->setUI8AL( quest->getUI8CL() );
        quest->setUI8BH( quest->getUI8DH() );
      }
      player.updateQuest( *quest );
    }
  }

  // The six 3.3 banks have independent byte capacities. IDs start at one in each bank.
  std::pair< size_t, uint8_t > flagFor( uint32_t contentId )
  {
    struct Bank {
      uint32_t first;
      uint32_t count;
      size_t offset;
    };
    static constexpr Bank banks[] = {
            { 30001, 38, 0 },
            { 1, 46, 28 },
            { 10001, 14, 46 },
            { 20001, 42, 56 },
            { 40001, 12, 62 },
            { 50001, 5, 64 } };
    for( const auto& bank : banks )
    {
      const auto bit = contentId - bank.first;
      if( bit < bank.count )
        return { bank.offset + bit / 8, static_cast< uint8_t >( 1u << ( bit % 8 ) ) };
    }
    return { 0, 0 };
  }

  bool setFlag( DutyProgress::Flags& flags, uint32_t contentId )
  {
    const auto [ index, mask ] = flagFor( contentId );
    if( !mask || ( flags[ index ] & mask ) )
      return false;
    flags[ index ] |= mask;
    return true;
  }
}// namespace

void DutyProgress::setGuildhestBonuses( uint32_t workIndex, uint16_t bonuses )
{
  if( workIndex < m_guildhestBonuses.size() )
  {
    m_guildhestBonuses[ workIndex ] = bonuses;
  }
}

DutyProgress::GuildhestFlags DutyProgress::guildhestClears() const
{
  // Each save row holds one class's duties. The profile holds two bytes of class flags per duty.
  GuildhestFlags flags{};
  auto& exd = Common::Service< Data::ExdData >::ref();
  for( uint8_t id = 1; id <= static_cast< uint8_t >( Common::ClassJob::Astrologian ); ++id )
  {
    auto row = exd.getRow< Excel::ClassJob >( id );
    if( !row || row->data().MainClass != id )
    {
      continue;
    }

    const auto& job = row->data();
    const auto slot = job.BattleClassIndex;
    if( slot < 0 || slot >= 16 || job.WorkIndex < 0 || job.WorkIndex >= m_guildhestBonuses.size() )
    {
      continue;
    }

    const auto bonuses = m_guildhestBonuses[ job.WorkIndex ];
    for( size_t duty = 0; duty < flags.size() / 2; ++duty )
    {
      if( bonuses & ( 1u << duty ) )
      {
        flags[ 2 * duty + slot / 8 ] |= 1u << ( slot % 8 );
      }
    }
  }
  return flags;
}

const DutyProgress::Flags& DutyProgress::unlocks() const
{
  return m_unlocks;
}

const DutyProgress::Flags& DutyProgress::clears() const
{
  return m_clears;
}

bool DutyProgress::isUnlocked( uint32_t contentId ) const
{
  const auto [ index, mask ] = flagFor( contentId );
  return ( m_unlocks[ index ] & mask ) != 0;
}

bool DutyProgress::isCleared( uint32_t contentId ) const
{
  const auto [ index, mask ] = flagFor( contentId );
  return ( m_clears[ index ] & mask ) != 0;
}

void DutyProgress::load( const std::vector< uint8_t >& unlocks, const std::vector< uint8_t >& clears )
{
  m_unlocks.fill( 0 );
  m_clears.fill( 0 );
  m_guildhestBonuses.fill( 0 );
  if( unlocks.size() == m_unlocks.size() )
    std::copy( unlocks.begin(), unlocks.end(), m_unlocks.begin() );
  if( clears.size() == m_clears.size() )
    std::copy( clears.begin(), clears.end(), m_clears.begin() );
}

void DutyProgress::restore( Entity::Player& player )
{
  // Existing characters may already be past an unlock or turn-in.
  for( const auto& entry : dutyQuests() )
  {
    auto quest = player.getQuest( entry.questId );
    const bool finished = player.isQuestCompleted( entry.questId );
    if( finished || ( entry.unlockSeq && quest && quest->getSeq() >= entry.unlockSeq ) )
      setFlag( m_unlocks, entry.contentId );
    if( entry.clearSeq && ( finished || ( quest && quest->getSeq() >= entry.clearSeq ) ) )
      setFlag( m_clears, entry.contentId );
  }
  for( auto id = firstGuildhest; id < lastGuildhestInChain; ++id )
    if( isCleared( id ) )
      setFlag( m_unlocks, id + 1 );
}

void DutyProgress::onQuest( Entity::Player& player, const Quest& quest )
{
  for( const auto& entry : dutyQuests() )
  {
    if( entry.unlockSeq && quest.getId() == entry.questId && quest.getSeq() >= entry.unlockSeq )
      unlock( player, entry.contentId );
  }
}

bool DutyProgress::unlock( Entity::Player& player, uint32_t contentId )
{
  if( !setFlag( m_unlocks, contentId ) )
    return false;
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), Network::ActorControl::SetContentOpenFlag, contentId, 1 );
  return true;
}

bool DutyProgress::complete( Entity::Player& player, uint32_t contentId )
{
  if( !isUnlocked( contentId ) )
    return false;
  const bool firstClear = setFlag( m_clears, contentId );
  if( firstClear )
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), Network::ActorControl::SetContentClearFlag, contentId, 1 );
  if( contentId >= firstGuildhest && contentId < lastGuildhestInChain )
    unlock( player, contentId + 1 );

  creditDutyItem( player, contentId );
  Relic::awardUpgrade( player, contentId );
  const auto main = player.getEquippedWeapon();
  for( const auto& w : Relic::weapons )
    if( auto quest = player.getQuest( w.quest ); quest && Relic::credit( *quest, contentId, player.getClass(), main ? main->getId() : 0 ) )
      player.updateQuest( *quest );
  for( auto id : { 65893, 65894, 65895, 65896, 66677, 67206 } )
    if( auto quest = player.getQuest( id ); quest && ZodiacDuty::credit( *quest, contentId ) )
      player.updateQuest( *quest );

  // A repeated clear can still satisfy a quest that was abandoned and accepted again.
  for( const auto& entry : dutyQuests() )
  {
    if( !entry.clearSeq || entry.contentId != contentId )
      continue;
    if( auto quest = player.getQuest( entry.questId ); quest && quest->getSeq() == entry.unlockSeq )
    {
      // Only a clear that advances the quest changes this player's destination.
      if( entry.exitPopRange && !player.setInstanceReturn( entry.exitPopRange ) )
        Logger::warn( "Duty {} has no return point for range {}", contentId, entry.exitPopRange );
      // King of the Hull needs Mistbeard's coffer in the trade window.
      if( entry.questId == 67062 - 65536 )
        quest->setUI8BH( 1 );
      quest->setSeq( entry.clearSeq );
      player.updateQuest( *quest );
    }
  }
  return firstClear;
}
