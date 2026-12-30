#pragma once

#include <vector>

#include "ForwardsZone.h"
#include <set>
#include <string>

namespace Sapphire::World
{
  class CompanionGear;

  // Companion actors are local to the owner's session. They never own a client
  // socket, game account or charainfo row.
  class OfflineParty
  {
  public:
    static void prepareGear();
    static void update( Entity::Player& owner, uint64_t tickCount );
    static void syncLevels( Entity::Player& owner );
    static bool beginDuty( Entity::Player& owner, uint8_t slots );
    static void endDuty( Entity::Player& owner );
    static void resetDuty( Entity::Player& owner );
    static void logout( Entity::Player& owner );
    static void displace( Entity::Player& player, const Common::Vector3& destination, bool knockback = false );
    static void fall( Entity::Player& player, uint64_t now, float distance );
    static void rideLift( Entity::Player& owner, const Common::Vector3& destination );
    static Entity::PlayerPtr find( uint32_t id );
    static bool isCompanion( uint32_t id );
    static void syncBoundEncounterId( Entity::Player& owner );
    static void addActionTargets( Entity::Chara& source, std::set< Entity::GameObjectPtr >& targets, bool includeSelf, bool includeDead );
    static bool canResolveAction( Entity::Chara& source, Entity::Chara& target, bool includeDead = false );
    static std::vector< Entity::PlayerPtr > getLootCandidates( Entity::Player& owner, uint32_t itemId );
    static bool grantLoot( Entity::Player& owner, uint32_t memberId, uint32_t itemId );
    static bool handleCommand( Entity::Player& owner, const std::string& message );
    static bool dismissByName( Entity::Player& owner, const std::string& name );
    static uint32_t absorb( Entity::Player& owner, uint32_t damage );

  private:
    friend class OfflinePartyTest;
    friend class LivingWorld;

    static void setEnlistment( Entity::Player& member, uint16_t slot );
    static void setAppearance( Entity::Player& member, const std::string& name, uint8_t race, size_t variant );
    static Entity::PlayerPtr createAdventurer( Entity::Player& owner, uint32_t id, const std::string& name, uint8_t race, uint8_t job, uint8_t level );
    static std::vector< Entity::BNpcPtr > nearbyEnemies( const Entity::Player& owner );

    static void updateGear( Entity::Player& owner, std::size_t slotIndex );
    static void refreshStats( Entity::Player& member, CompanionGear& gear, bool restore = true );
    static void refreshLineup( Entity::Player& owner );
    static void equipCrossClass( Entity::Player& member );
    static void configureMember( Entity::Player& owner, std::size_t slotIndex );
    static bool summon( Entity::Player& owner, std::size_t slotIndex );
  };
}// namespace Sapphire::World
