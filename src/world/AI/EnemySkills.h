#pragma once

#include <cstdint>
#include <vector>
#include "ForwardsZone.h"
#include "Action/ActionLut.h"

namespace Sapphire::World::AI
{
  struct EnemySkill
  {
    uint32_t id{}, delayMs{}, cooldownMs{}, castMs{};
    float minRange{}, range{};
    uint8_t minHp{}, maxHp{};
    bool self{}, once{};
    Action::ActionEntry effects{};
  };

  // Catalogue entries are immutable after world startup. Only timers belong to a combat state.
  class EnemySkills
  {
  public:
    static void load();
    static const Action::ActionEntry* catalogueEffect( uint32_t actionId, bool quest = false );
    static void configureSpawn( Entity::BNpc& actor );
    void disengage();
    void begin( uint32_t territory, uint32_t name, uint32_t base, uint32_t layout, uint8_t level );
    const EnemySkill* ready( uint64_t now, float hp, float distance, bool woundedAllyInRange = false );
    void recordCast( const EnemySkill& skill, uint64_t now );
    bool update( Entity::BNpc& actor, Entity::Chara& target, Sapphire::Territory& zone, uint64_t now, float distance );

  private:
    const std::vector< EnemySkill >* m_rules{};
    std::vector< uint64_t > m_due;
    uint64_t m_nextCheck{};
    std::weak_ptr< Action::Action > m_cast;
    const char* m_lastBlock{};
  };
}
