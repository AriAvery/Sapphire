#include "AetherCurrents.h"

#include <Actor/Player.h>
#include <DatCategories/InstanceObjectParser.h>
#include <Exd/ExdData.h>
#include <Network/CommonActorControl.h>
#include <Network/PacketWrappers/EventLogMessagePacket.h>
#include <Network/Util/PacketUtil.h>
#include <Service.h>
#include <Territory/InstanceObjectCache.h>
#include <Util/UtilMath.h>
#include <WorldServer.h>
#include <algorithm>

namespace Excel
{
  struct AetherCurrent
  {
    uint32_t Quest;
  };

  struct AetherCurrentCompFlgSet
  {
    int32_t Territory;
    uint8_t Count;
  };
}

namespace Sapphire::World
{
  namespace
  {
    constexpr uint16_t DivineIntervention = 1597;
    constexpr uint32_t AttunementMessage = 3715;
    constexpr uint32_t AttunementEffect = 244;
    constexpr float InteractionRange = 4.f;
    constexpr uint32_t LayoutPlacement = 1;

    const auto& currentRows()
    {
      static const auto rows = Common::Service< Data::ExdData >::ref().getRows< Excel::AetherCurrent >();
      return rows;
    }

    void setBit( AetherCurrents::Flags& flags, size_t index, bool value )
    {
      const auto mask = 1u << ( index % 8 );
      auto& byte = flags[ index / 8 ];
      byte = value ? byte | mask : byte & ~mask;
    }
  }

  bool AetherCurrents::attuned( size_t index ) const
  {
    return index / 8 < m_flags.size() && ( m_flags[ index / 8 ] & ( 1u << ( index % 8 ) ) );
  }

  void AetherCurrents::restore( Entity::Player& player, const std::vector< uint8_t >& saved )
  {
    m_flags.fill( 0 );
    if( saved.size() == m_flags.size() )
    {
      std::copy( saved.begin(), saved.end(), m_flags.begin() );
    }

    // Existing characters may have earned quest currents before their first save.
    for( const auto& [ handler, row ] : currentRows() )
    {
      const auto index = static_cast< uint16_t >( handler );
      if( row->data().Quest && index / 8 < m_flags.size() )
      {
        setBit( m_flags, index, player.isQuestCompleted( row->data().Quest ) );
      }
    }
  }

  AetherCurrents::Progress AetherCurrents::progress( uint16_t territory, std::optional< size_t > current ) const
  {
    // Each area owns a consecutive range of currents in sheet key order.
    static const auto rows = Common::Service< Data::ExdData >::ref().getRows< Excel::AetherCurrentCompFlgSet >();
    Progress result;
    size_t first = 0;
    for( uint8_t id = 1; id <= 8; ++id )
    {
      const auto row = rows.find( id );
      if( row == rows.end() || !row->second->data().Count )
      {
        break;
      }
      const auto& area = row->second->data();
      const auto end = first + area.Count;
      if( current && first <= *current && *current < end )
      {
        result.areaId = id;
      }
      auto index = first;
      while( index < end && attuned( index ) )
      {
        ++index;
      }
      if( index == end )
      {
        result.completed |= 1u << ( id - 1 );
        result.permitted |= area.Territory == territory;
      }
      first = end;
    }
    return result;
  }

  uint8_t AetherCurrents::completedAreas() const
  {
    return progress().completed;
  }

  bool AetherCurrents::permitsFlight( uint16_t territory ) const
  {
    return progress( territory ).permitted;
  }

  void AetherCurrents::change( Entity::Player& player, uint32_t handler, bool enable )
  {
    using namespace Network::ActorControl;
    using namespace Network::Util::Packet;
    const auto index = static_cast< uint16_t >( handler );
    if( index / 8 >= m_flags.size() || attuned( index ) == enable )
    {
      return;
    }
    setBit( m_flags, index, enable );
    const auto state = progress( player.getTerritoryTypeId(), index );
    if( !state.areaId )
    {
      setBit( m_flags, index, !enable );
      return;
    }
    const bool complete = state.completed & ( 1u << ( state.areaId - 1 ) );
    const bool permit = ( complete || !enable ) && state.permitted;
    player.afterCommit( [&player, handler, enable, area = state.areaId, complete, permit]
    {
      const auto id = player.getId();
      if( enable )
      {
        auto message = Network::Packets::WorldPackets::Server::makeEventLogMessage( id, 0, AttunementMessage, {} );
        Common::Service< WorldServer >::ref().queueForPlayer( player.getCharacterId(), message );
      }
      sendActorControlSelf( player, id, SetAetherCurrentAttunement, handler, complete, area, permit, 0, !enable );
      if( enable )
      {
        sendActorControl( player, id, CreateVfxOnGameObjects, id, id, 0, AttunementEffect );
      }
    } );
  }

  void AetherCurrents::onQuest( Entity::Player& player, uint16_t questId, bool complete )
  {
    for( const auto& [ handler, row ] : currentRows() )
    {
      if( row->data().Quest && static_cast< uint16_t >( row->data().Quest ) == questId )
      {
        change( player, handler, complete );
        return;
      }
    }
  }

  void AetherCurrents::onTalk( Entity::Player& player, uint64_t actorId, uint32_t handler )
  {
    if( actorId >> 32 != LayoutPlacement || !player.isQuestCompleted( DivineIntervention ) )
    {
      return;
    }
    auto& objects = Common::Service< InstanceObjectCache >::ref();
    const auto object = objects.getEObj( static_cast< uint32_t >( actorId ) );
    if( !object || objects.getEObjByBaseId( player.getTerritoryTypeId(), object->header.BaseId ) != object )
    {
      return;
    }
    const auto& point = object->header.Transformation.Translation;
    const Common::Vector3 position{ point.x, point.y, point.z };
    if( !( Common::Util::distance( player.getPos(), position ) <= InteractionRange ) )
    {
      return;
    }
    auto& exd = Common::Service< Data::ExdData >::ref();
    const auto row = exd.getRow< Excel::EObj >( object->header.BaseId );
    if( !row || row->data().EventHandler != handler )
    {
      return;
    }
    const auto current = currentRows().find( handler );
    if( current != currentRows().end() && !current->second->data().Quest )
    {
      change( player, handler, true );
    }
  }
}
