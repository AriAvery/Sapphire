#pragma once

#include <Network/GamePacket.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <ForwardsCommon.h>
#include <string>
#include <cstring>
#include <cassert>

namespace Sapphire::Network::Packets::WorldPackets::Server
{

  class EffectPacket1 : public ZoneChannelPacket< FFXIVIpcActionResult1, FFXIVIpcActionResult1::WireSize >
  {
  public:
    EffectPacket1( uint64_t sourceId, uint32_t targetId, uint32_t actionId ) :
      ZoneChannelPacket< FFXIVIpcActionResult1, FFXIVIpcActionResult1::WireSize >( static_cast< uint32_t >( sourceId ), targetId )
    {
      m_data.Flag = 0;
      m_data.ActionKey = actionId;
      m_data.Action = static_cast< uint16_t >( actionId );
      m_data.ActionKind = 1;

      m_data.LockTime = 0.6f;
      m_data.MainTarget = static_cast< uint64_t >( targetId );
      m_data.Target = targetId;

      //m_data.ActionArg = Common::ActionEffectDisplayType::ShowActionName;
      m_data.BallistaEntityId = Common::INVALID_GAME_OBJECT_ID;

      std::memset( &m_data.CalcResult, 0, sizeof( Common::CalcResult ) );
    }

    void addTargetEffect( const Common::CalcResultParam& effect )
    {
      if( m_targetEffectCount < std::size( m_data.CalcResult.CalcResultTg ) )
        m_data.CalcResult.CalcResultTg[ m_targetEffectCount++ ] = effect;
    }

    void addSourceEffect( const Common::CalcResultParam& effect )
    {
      if( m_sourceEffectCount < std::size( m_data.CalcResult.CalcResultCt ) )
        m_data.CalcResult.CalcResultCt[ m_sourceEffectCount++ ] = effect;
    }

    void setItemKey( uint32_t itemKey )
    {
      m_data.ActionKey = itemKey;
      m_data.ActionKind = Common::ActionKind::ACTION_KIND_ITEM;
      setDisplayType( Common::ActionEffectDisplayType::ShowItemName );
    }

    void setMountKey( uint16_t mountId )
    {
      m_data.ActionKey = mountId;
      m_data.ActionKind = Common::ActionKind::ACTION_KIND_MOUNT;
      m_data.LockTime = 0.1f;
    }

    void setActionId( uint16_t actionId )
    {
      m_data.Action = actionId;
    }

    void setDisplayType( Common::ActionEffectDisplayType displayType )
    {
      m_data.ActionArg = displayType;
    }

    void setEffectFlags( uint32_t effectFlags )
    {
      m_data.Flag = effectFlags;
    }

    void setRotation( uint16_t rotation )
    {
      m_data.DirTarget = rotation;
    }

    void setTargetActor( const uint32_t targetId )
    {
      m_data.MainTarget = static_cast< uint64_t >( targetId );

      FFXIVPacketBase::setTargetActor( targetId );
    }

    void setRequestId( uint16_t requestId )
    {
      m_data.RequestId = static_cast< uint32_t >( requestId );
    }

    void setResultId( uint32_t resultId )
    {
      m_data.ResultId = resultId;
    }

  private:
    uint8_t m_targetEffectCount{ 0 };
    uint8_t m_sourceEffectCount{ 0 };
  };

  template< typename... Args >
  std::shared_ptr< EffectPacket1 > makeEffectPacket1( Args... args )
  {
    return std::make_shared< EffectPacket1 >( args... );
  }
}

