#pragma once

#include <map>
#include <set>
#include <Fate/Fate.h>

namespace Sapphire::World::Manager
{
  class FateMgr
  {
  public:
    explicit FateMgr( Sapphire::Territory& territory );

    void update( uint64_t time );
    void clearPlayer( Entity::Player& player );
    void leave( Entity::Player& player );
    const Fate* activeFate( uint16_t id ) const;
    void onDeath( Entity::BNpc& npc );
    void interact( Entity::Player& player );
    void onTalk( Entity::Player& player, uint32_t actorId );
    void onCollect( Entity::Player& player, uint32_t actorId );
    void onYield( Entity::Player& player, uint16_t scene, uint8_t resumeId, uint8_t count, const std::vector< uint32_t >& results );
    void handleCommand( Entity::Player& player, uint16_t command, uint32_t id, uint32_t value );

  private:
    friend class FateSmokeTest;

    bool eligible( const Fate& fate, uint64_t time ) const;
    bool tryStartSequel( uint64_t time, size_t active );
    void roll( uint64_t time, size_t active );
    void activate( Fate& fate, uint64_t time );
    void start( Fate& fate, uint64_t time );
    void finish( Fate& fate, uint64_t time, bool success, bool allowFollowUps = true );
    void remove( Fate& fate );
    void expireRetained();
    static void removeContext( Fate& fate, Entity::Player& player );
    void updatePlayer( Fate& fate, Entity::Player& player );
    void setParticipation( Entity::Player& player, uint16_t id, uint8_t syncLevel );

    struct Rotation {
      size_t maxActive{ 4 };
      uint32_t intervalMs{ 20000 };
      uint8_t levelAllowance{ 5 };

      static Rotation load( const std::string& path );
    };

    Sapphire::Territory& m_territory;
    Rotation m_rotation;
    std::map< uint16_t, Fate > m_fates;
    std::set< uint32_t > m_directorPlayers;
    uint64_t m_nextRoll{ 0 };
    uint64_t m_nextUpdate{ 0 };
    std::map< uint16_t, uint64_t > m_followUps;
    Encounter::EncounterPtr m_retainedEncounter;
    uint64_t m_retainedUntil{ 0 };
  };
}// namespace Sapphire::World::Manager
