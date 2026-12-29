#pragma once

#include <Network/GamePacket.h>
#include <ForwardsCommon.h>
#include <Quest/QuestRequirements.h>

namespace Sapphire::Network::Packets::WorldPackets::Server
{

  class InitZonePacket : public ZoneChannelPacket< FFXIVIpcInitZone >
  {
  public:
    enum Flag : uint8_t
    {
      Login = 0x01,
      EnterDuty = 0x02,
      DutyTransfer = 0x0A
    };

    InitZonePacket( Entity::Player& player, Territory& territory ) : ZoneChannelPacket< FFXIVIpcInitZone >( player.getId(), player.getId() )
    {
      initialize( player, territory );
    };

  private:
    void initialize( Entity::Player& player, Territory& territory )
    {
      m_data.ZoneId = territory.getTerritoryTypeId();
      m_data.TerritoryType = territory.getTerritoryTypeId();
      m_data.TerritoryIndex = 0;
      m_data.WeatherId = static_cast< uint8_t >( territory.getCurrentWeather() );
      // Duty and solo-battle entries in the captures use 0x0A or 0x2A with
      // 40-byte movement. Keep the shared bits and preserve normal login flags.
      const bool instance = territory.getAsInstanceContent() || territory.getAsQuestBattle();
      m_data.Flag = player.isLogin() ? Login : instance ? DutyTransfer : 0;
      m_data.FestivalEid0 = territory.getCurrentFestival().first;
      m_data.FestivalPid0 = territory.getCurrentFestival().second;
      m_data.LayerSetId = World::QuestRequirements::storyLayerSet( player, m_data.TerritoryType );
      m_data.Pos[ 0 ] = player.getPos().x;
      m_data.Pos[ 1 ] = player.getPos().y;
      m_data.Pos[ 2 ] = player.getPos().z;
    };
  };
  template< typename... Args >
  std::shared_ptr< InitZonePacket > makeInitZone( Args&&... args )
  {
    return std::make_shared< InitZonePacket >( std::forward< Args >( args )... );
  }
}// namespace Sapphire::Network::Packets::WorldPackets::Server
