#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <ForwardsZone.h>
#include <Util/Util.h>
#include <unordered_map>

namespace Sapphire::World { class Task; }

namespace Sapphire::World::Manager
{

  struct WarpInfo
  {
    uint32_t m_targetTerritoryId;
    Common::WarpType m_warpType;
    Common::Vector3 m_targetPos;
    float m_targetRot;
  };

  class WarpMgr
  {
  public:
    WarpMgr() = default;

    /// <summary>
    /// request to move a player to specified territory guid and position, with given WarpType
    /// </summary>
    /// <param name="player"></param>
    /// <param name="warpType"></param>
    /// <param name="targetTerritoryId"></param>
    /// <param name="targetPos"></param>
    /// <param name="targetRot"></param>
    void requestMoveTerritory( Entity::Player& player, Common::WarpType warpType, uint32_t targetTerritoryId,
                               Common::Vector3 targetPos, float targetRot, Common::WarpEffect effect = Common::WarpEffect::Hide );

    /// <summary>
    /// request to move a player to specified territory type and position, with given WarpType
    /// </summary>
    /// <param name="player"></param>
    /// <param name="warpType"></param>
    /// <param name="targetTerritoryTypeId"></param>
    /// <param name="targetPos"></param>
    /// <param name="targetRot"></param>
    void requestMoveTerritoryType( Entity::Player& player, Common::WarpType warpType, uint32_t targetTerritoryId, Common::Vector3 targetPos, float targetRot );



    /// <summary>
    /// request to move a player to specified territory guid with given WarpType, position will be the same as before
    /// </summary>
    /// <param name="player"></param>
    /// <param name="warpType"></param>
    /// <param name="targetTerritoryId"></param>
    void requestMoveTerritory( Entity::Player& player, Common::WarpType warpType, uint32_t targetTerritoryId );

    /// <summary>
    /// request to move a player to specified territory type with given WarpType, position will be the same as before
    /// </summary>
    /// <param name="player"></param>
    /// <param name="warpType"></param>
    /// <param name="targetTerritoryTypeId"></param>
    void requestMoveTerritoryType( Entity::Player& player, Common::WarpType warpType, uint32_t targetTerritoryTypeId );

    /// <summary>
    /// handle player state pre-warp and tells client to warp player
    /// </summary>
    /// <param name="player"></param>
    /// <param name="warpType"></param>
    /// <param name="targetPos"></param>
    /// <param name="targetRot"></param>
    void requestWarp( Entity::Player& player, Common::WarpType warpType, Common::Vector3 targetPos, float targetRot,
                      Common::WarpEffect effect = Common::WarpEffect::Hide );

    /// <summary>
    /// handle a same-territory aethernet warp, including the departure effect
    /// </summary>
    /// <param name="player"></param>
    /// <param name="pos"></param>
    /// <param name="rot"></param>
    void requestLocalAethernet( Entity::Player& player, Common::Vector3 pos, float rot );

    /// <summary>
    /// handle player state post-warp after client is done loading
    /// </summary>
    /// <param name="player"></param>
    bool finishWarp( Entity::Player& player );
    bool acknowledgeWarp( Entity::Player& player );
    void cancelWarp( Entity::Player& player );
    Entity::PlayerPtr beginTransfer( uint32_t id, const Task& task );

    /// <summary>
    /// teleport a player to specified aetheryte and teleport type (teleport, return, etc)
    /// </summary>
    /// <param name="player"></param>
    /// <param name="aetheryteId"></param>
    /// <param name="teleportType"></param>
    bool requestPlayerTeleport( Entity::Player& player, uint16_t aetheryteId, uint8_t teleportType );
    bool executeTeleportQuery( Entity::Player& player );
    bool hasPendingWarp( const Entity::Player& player ) const;

    void requestPopRange( Entity::Player& player, Common::WarpType warpType, uint32_t popRangeId );

  private:
    bool tryTeleport( Entity::Player& player, uint16_t aetheryteId, uint8_t teleportType,
                      const Common::PlayerTeleportQuery* quote = nullptr );
    void discardPending( uint32_t id );
    struct PendingWarp
    {
      std::weak_ptr< Entity::Player > player;
      std::shared_ptr< Task > queued;
      Common::WarpType type;
      uint32_t origin;
      uint32_t destination;
      bool acknowledged = false;
    };
    std::unordered_map< uint32_t, PendingWarp > m_pending;

  };

}
