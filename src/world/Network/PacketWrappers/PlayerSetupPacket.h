#pragma once

#include <Network/GamePacket.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include "Actor/Player.h"
#include <ForwardsCommon.h>

namespace Sapphire::Network::Packets::WorldPackets::Server
{

  /**
  * @brief The Client Player Initialization packet. This must be sent to the client
  * once upon connection to configure the UI.
  */
  class PlayerSetupPacket : public ZoneChannelPacket< FFXIVIpcPlayerStatus >
  {
  public:
    PlayerSetupPacket( Entity::Player& player ) :
      ZoneChannelPacket< FFXIVIpcPlayerStatus >( player.getId(), player.getId() )
    {
      initialize( player );
    };

  private:
    void initialize( Entity::Player& player )
    {
      m_data.CharaId = player.getCharacterId();
      const auto& journal = player.tribalJournal();
      for( size_t i = 0; i < journal.reputation.size(); ++i )
      {
        m_data.BeastReputationRank[ i ] = player.tribalRank( static_cast< uint8_t >( i + 1 ) );
        m_data.BeastReputationValue[ i ] = m_data.BeastReputationRank[ i ] == Sapphire::World::TribalJournal::alliedRank
                                           ? 0 : journal.reputation[ i ];
      }

      m_data.RestPoint = player.getRestPoint();
      m_data.EntityId = player.getId();
      m_data.Race = player.getLookAt( Common::CharaLook::Race );
      m_data.Tribe = player.getLookAt( Common::CharaLook::Tribe );
      m_data.Sex = player.getLookAt( Common::CharaLook::Gender );
      m_data.ClassJob = static_cast< uint8_t >( player.getClass() );
      m_data.FirstClass = static_cast< uint8_t >( player.getFirstClass() );
      //m_data.maxLevel = player.getLevel();
      m_data.GuardianDeity = static_cast< uint8_t >( player.getGuardianDeity() );
      m_data.BirthMonth = player.getBirthMonth();
      m_data.Birthday = player.getBirthDay();
      m_data.StartTown = player.getStartTown();
      m_data.HomePoint = player.getHomepoint();
      const auto& poses = player.getPosePreferences();
      std::copy( poses.begin(), poses.end(), m_data.PoseEmoteType );

      memset( &m_data.Name[ 0 ], 0, sizeof( m_data.Name ) );
      strcpy( reinterpret_cast< char* >( m_data.Name ), player.getName().c_str() );

      memcpy( m_data.Aetheryte, player.getAetheryteArray().data(), sizeof( m_data.Aetheryte ) );
      const auto& currents = player.aetherCurrents();
      m_data.AetherCurrentCompFlags = currents.completedAreas();
      std::copy( currents.flags().begin(), currents.flags().end(), m_data.AetherCurrentFlags );
      memcpy( m_data.ChocoboTaxiStand, player.getChocoboTaxiStands().data(), sizeof( m_data.ChocoboTaxiStand ) );
      const auto& buddyName = player.getBuddyName();
      const auto& progress = player.battleBuddy().progress();
      m_data.Pet = player.summon().kind();
      m_data.BuddyRank = progress.rank;
      m_data.BuddyRankExceeded = progress.cap - 10;
      m_data.BuddyExp = progress.exp;
      m_data.BuddySkillPoint = progress.points();
      m_data.BuddyCommand = player.battleBuddy().active() ? player.battleBuddy().stance() : Entity::BattleBuddy::Free;
      std::copy( progress.skills.begin(), progress.skills.end(), m_data.BuddySkillLine );
      std::copy( progress.barding.begin(), progress.barding.end(), m_data.BuddyPossession );
      const auto length = buddyName.copy( m_data.BuddyName, sizeof( m_data.BuddyName ) - 1 );
      m_data.BuddyName[ length ] = '\0';

      // Set the class levels and exp.
      for( uint8_t i = 0; i < Common::ARRSIZE_CLASSJOB; ++i )
      {
        m_data.Lv[ i ] = player.getClassArray()[ i ];
        m_data.Exp[ i ] = player.getExpArray()[ i ];
      }

      // The supply list indexes the eight crafting classes followed by the three gatherers.
      for( size_t i = 0; i < std::size( m_data.GCSupplyClassLevel ); ++i )
        m_data.GCSupplyClassLevel[ i ] = player.getLevelForClass(
          static_cast< Common::ClassJob >( static_cast< uint8_t >( Common::ClassJob::Carpenter ) + i ) );

      std::copy_n( player.getOrchestrionBitmask().begin(), std::size( m_data.OrchestrionRolls ), m_data.OrchestrionRolls );

      memcpy( m_data.Companion, player.getMinionGuideBitmask().data(), sizeof( m_data.Companion ) );

      memcpy( m_data.MountList, player.getMountGuideBitmask().data(), sizeof( m_data.MountList ) );

      const auto& cards = player.getTripleTriadCards();
      std::copy( cards.begin(), cards.end(), m_data.TripleTriadAcquireFlags );

      memcpy( m_data.Reward, player.getUnlockBitmask().data(), sizeof( m_data.Reward ) );

      memcpy( m_data.Discovery16, player.getDiscoveryBitmask().data(), sizeof( m_data.Discovery16 ) + sizeof( m_data.Discovery32 ) );

      memcpy( m_data.HowTo, player.getHowToArray().data(), sizeof( m_data.HowTo ) );

      // possibly max level or current level
   //   m_data.maxLevel = Common::MAX_PLAYER_LEVEL;
      m_data.ExpansionLevel = Common::CURRENT_EXPANSION_ID;

    };
  };
  template< typename... Args >
  std::shared_ptr< PlayerSetupPacket > makePlayerSetup( Args... args )
  {
    return std::make_shared< PlayerSetupPacket >( args... );
  }
}// namespace Sapphire::Network::Packets::WorldPackets::Server
