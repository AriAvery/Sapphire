#pragma once

#include <Network/GamePacket.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Util/UtilMath.h>
#include <ForwardsCommon.h>
#include <string>
#include <cstring>
#include <cassert>

namespace Sapphire::Network::Packets::WorldPackets::Server
{

  class EffectPacket : public ZoneChannelPacket< FFXIVIpcActionResult, FFXIVIpcActionResult::WireSize >
  {
  public:
    EffectPacket( uint64_t sourceId, uint32_t mainTarget, uint32_t actionId ) :
      ZoneChannelPacket< FFXIVIpcActionResult, FFXIVIpcActionResult::WireSize >( static_cast< uint32_t >( sourceId ), mainTarget )
    {
      m_data.Flag = 0;
      m_data.ActionKey = actionId;
      m_data.Action = static_cast< uint16_t >( actionId );
      m_data.ActionKind = 1;

      m_data.MainTarget = static_cast< uint64_t >( mainTarget );
      m_data.BallistaEntityId = Common::INVALID_GAME_OBJECT_ID;

      m_data.LockTime = 0.6f;

      m_data.TargetCount = 0;

      std::memset( m_data.CalcResult, 0, sizeof( Common::CalcResult ) * 16 );
    }

    // Each target owns four target and four caster effects. Multiple effects
    // on one target (damage, stun, drain) must share a single packet row.
    void addTargetEffect( const Common::CalcResultParam& effect, uint64_t target )
    {
      addEffect( target, effect, false );
    }

    void addEffect( uint64_t target, const Common::CalcResultParam& effect, bool toSource )
    {
      size_t row = 0;
      while( row < m_data.TargetCount && m_data.Target[ row ] != target )
        ++row;
      if( row == std::size( m_data.Target ) )
        return;
      if( row == m_data.TargetCount )
        m_data.Target[ m_data.TargetCount++ ] = target;

      auto& result = m_data.CalcResult[ row ];
      auto& slots = toSource ? result.CalcResultCt : result.CalcResultTg;
      auto& count = toSource ? m_sourceEffectCount[ row ] : m_targetEffectCount[ row ];
      if( count < std::size( slots ) )
        slots[ count++ ] = effect;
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

    void setRequestId( uint16_t requestId )
    {
      m_data.RequestId = static_cast< uint32_t >( requestId );
    }

    void setResultId( uint32_t resultId )
    {
      m_data.ResultId = static_cast< uint32_t >( resultId );
    }

    void setTargetPosition( Common::Vector3& pos )
    {
      m_data.TargetPos[ 0 ] = Common::Util::floatToUInt16( pos.x );
      m_data.TargetPos[ 1 ] = Common::Util::floatToUInt16( pos.y );
      m_data.TargetPos[ 2 ] = Common::Util::floatToUInt16( pos.z );
    }
  private:
    uint8_t m_targetEffectCount[16]{};
    uint8_t m_sourceEffectCount[16]{};
  };

  template< typename... Args >
  std::shared_ptr< EffectPacket > makeEffectPacket( Args... args )
  {
    return std::make_shared< EffectPacket >( args... );
  }

}
