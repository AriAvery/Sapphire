#pragma once

#include <vector>
#include <Common.h>

#include "ForwardsZone.h"
#include <spdlog/fmt/fmt.h>
#include "MgrUtil.h"
#include "Notifications/Forwards.h"

namespace Sapphire::World
{
  class OfflinePartyTest;
}

namespace Sapphire::World::Manager
{
  class PlayerMgr
  {
    friend class Sapphire::World::OfflinePartyTest;

  public:
    PlayerMgr() = default;

    std::string getPlayerNameFromDb( uint64_t characterId, bool forceDbLoad = false );
    Entity::PlayerPtr findPlayer( uint32_t entityId ) const;
    Entity::PlayerPtr findPlayer( uint64_t characterId ) const;
    Entity::PlayerPtr findPlayer( const std::string& playerName ) const;
    Entity::PlayerPtr getPlayer( uint32_t entityId );
    Entity::PlayerPtr getPlayer( uint64_t characterId );
    Entity::PlayerPtr getPlayer( const std::string& playerName );
    std::vector< Entity::PlayerPtr > searchPlayersByName( const std::string& playerName );
    Entity::PlayerPtr addPlayer( uint64_t characterId );
    Entity::PlayerPtr loadPlayer( uint32_t entityId );
    Entity::PlayerPtr loadPlayer( uint64_t characterId );
    Entity::PlayerPtr loadPlayer( const std::string& playerName );
    bool loadPlayers();
    Entity::PlayerPtr syncPlayer( uint64_t characterId );


    void onSkillProc( Entity::Player& player, uint8_t index );

    void sendLoginMessage( Sapphire::Entity::Player& player );

    void onLogin( const Notifications::PlayerLoggedIn& event );
    void onDeath( const Notifications::PlayerDied& event );
    void onLogout( const Notifications::PlayerLoggedOut& event );
    void sendZoneInSetup( Sapphire::Entity::Player& player );

    void onUpdate( Sapphire::Entity::Player& player, uint64_t tickCount );

    enum class ExpSource { Reward, Monster, Fate, Trade };
    void onMonsterKill( Entity::Player& player, const Entity::BNpc& enemy, uint32_t exp );
    uint32_t onGainExp( Sapphire::Entity::Player& player, uint32_t exp, ExpSource source = ExpSource::Reward,
                        uint32_t sourceId = Common::INVALID_GAME_OBJECT_ID, uint32_t chainBonus = 0 );

    void onDiscoverArea( Sapphire::Entity::Player& player, int16_t mapId, int16_t subId );

    void onNpcKillCredited( const Notifications::NpcKillCredited& event );

    void onExitInstance( Sapphire::Entity::Player& player );

    void onClassJobChanged( Sapphire::Entity::Player& player, Common::ClassJob classJob );

    void onLevelChanged( Sapphire::Entity::Player& player, uint8_t level );

  //////////// Helpers

    static void sendServerNotice( Sapphire::Entity::Player& player, const std::string& message );
    template< typename... Args >
    static void sendServerNotice( Sapphire::Entity::Player& player, const std::string& message, const Args&... args )
    {
      sendServerNotice( player, fmt::format( message, args... ) );
    }

    static void sendUrgent( Sapphire::Entity::Player& player, const std::string& message );
    template< typename... Args >
    static void sendUrgent( Sapphire::Entity::Player& player, const std::string& message, const Args&... args )
    {
      sendUrgent( player, fmt::format( message, args... ) );
    }

    static void sendDebug( Sapphire::Entity::Player& player, const std::string& message );

    template< typename... Args >
    static void sendDebug( Sapphire::Entity::Player& player, const std::string& message, const Args&... args )
    {
      sendDebug( player, fmt::format( message, args... ) );
    }

    static void sendLogMessage( Sapphire::Entity::Player& player, uint32_t messageId, uint32_t param2 = 0, uint32_t param3 = 0,
                                uint32_t param4 = 0, uint32_t param5 = 0, uint32_t param6 = 0 );

    static void sendBattleTalk( Entity::Player& player, uint32_t battleTalkId, uint32_t handlerId,
                                uint8_t kind, uint32_t nameId, uint32_t talkerId, uint32_t time,
                                const std::vector< uint32_t >& params = {} );

  private:
    std::map< uint32_t, Entity::PlayerPtr > m_playerMapById;
    std::map< uint64_t, Entity::PlayerPtr > m_playerMapByCharacterId;
    std::map< std::string, Entity::PlayerPtr > m_playerMapByName;

    void checkAutoAttack( Entity::Player& player, uint64_t tickCount ) const;
  };


}
