#include "HuntBills.h"
#include "Actor/Player.h"
#include "Network/Util/PacketUtil.h"
#include <Database/DatabaseDef.h>
#include <Logging/Logger.h>
#include <Network/CommonActorControl.h>
#include <Service.h>
#include <algorithm>

namespace Sapphire::World
{
  using namespace Network::ActorControl;
  using Network::Util::Packet::sendActorControlSelf;

  namespace
  {
    bool validVariants( const std::vector< uint8_t >& values )
    {
      // The six MobHuntOrder ranges have different lengths. Zero means no bill.
      constexpr HuntBills::Variants lastVariant{ 50, 10, 10, 18, 17, 12 };
      if( values.size() != lastVariant.size() )
      {
        return false;
      }
      for( size_t i = 0; i < values.size(); ++i )
      {
        if( values[ i ] > lastVariant[ i ] )
        {
          return false;
        }
      }
      return true;
    }
  }

  bool HuntBills::restore( const std::vector< uint8_t >& offers, const std::vector< uint8_t >& accepted )
  {
    if( !validVariants( offers ) || !validVariants( accepted ) )
    {
      return false;
    }

    std::copy( offers.begin(), offers.end(), m_offers.begin() );
    std::copy( accepted.begin(), accepted.end(), m_accepted.begin() );
    return true;
  }

  void HuntBills::refreshOffers( Entity::Player& player )
  {
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
    const auto row = db.queryOne( Db::CHARA_HUNT_OFFERS, player.getCharacterId() );
    if( !row )
    {
      return;
    }

    const auto bytes = row->blob( "MobHuntOffers" );
    const std::vector< uint8_t > next( bytes.begin(), bytes.end() );
    if( !validVariants( next ) )
    {
      return;
    }

    for( size_t i = 0; i < Count; ++i )
    {
      if( m_offers[ i ] != next[ i ] )
      {
        m_offers[ i ] = next[ i ];
        sendActorControlSelf( player, player.getId(), SetMobHuntOrderVariant, i, next[ i ] );
      }
    }
  }

  bool HuntBills::save( Entity::Player& player, uint32_t slot, uint8_t variant )
  {
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
    const std::vector< uint8_t > offers( m_offers.begin(), m_offers.end() );
    const std::vector< uint8_t > previous( m_accepted.begin(), m_accepted.end() );
    auto next = previous;
    next[ slot ] = variant;
    try
    {
      if( db.execute( Db::CHARA_HUNT_ACCEPTED, next, player.getCharacterId(), offers, previous ) != 1 )
      {
        refreshOffers( player );
        return false;
      }
    }
    catch( const Mysql::Error& error )
    {
      Logger::error( "Failed to save hunt bill ({})", error.what() );
      return false;
    }

    m_accepted[ slot ] = variant;
    return true;
  }

  void HuntBills::accept( Entity::Player& player, uint32_t slot, uint32_t variant )
  {
    if( slot >= Count || !variant || variant != m_offers[ slot ] || variant == m_accepted[ slot ] )
    {
      return;
    }
    // The board unlocks the three daily Clan bills and its elite bill separately.
    constexpr std::array< uint32_t, Count > unlockQuest{ 0, 67655, 67656, 67657, 0, 67658 };
    if( slot == Allied || slot == AlliedElite )
    {
      if( !player.getGc() || !player.hasReward( Common::UnlockEntry::AlliedHunt ) )
      {
        return;
      }
    }
    else if( !player.isQuestCompleted( unlockQuest[ slot ] ) )
    {
      return;
    }

    if( save( player, slot, m_offers[ slot ] ) )
    {
      sendActorControlSelf( player, player.getId(), ReceiveMobHuntOrder, slot, variant );
    }
  }

  void HuntBills::discard( Entity::Player& player, uint32_t slot, uint32_t variant )
  {
    // The client sends the current offer even when discarding an older bill.
    if( slot >= Count || variant != m_offers[ slot ] || !m_accepted[ slot ] )
    {
      return;
    }

    if( save( player, slot, 0 ) )
    {
      sendActorControlSelf( player, player.getId(), ClearMobHuntOrder, slot );
    }
  }
}
