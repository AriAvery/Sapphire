#pragma once

#include "ForwardsZone.h"
#include <Common.h>
#include <array>

namespace Sapphire::Db { class Transaction; }

namespace Sapphire::Entity
{
  // The battle chocobo is separate from the cosmetic Companion (minion).
  class BattleBuddy
  {
  public:
    enum Command : uint8_t { Withdraw = 2, Follow, Free, Defender, Attacker, Healer };
    enum Line : uint8_t { Defense, Attack, Healing };
    struct Progress
    {
      uint32_t exp{ 0 };
      uint8_t rank{ 0 };
      uint8_t cap{ 10 };
      std::array< uint8_t, 3 > skills{};
      std::array< uint8_t, 8 > barding{};
      uint8_t points() const;
      uint32_t nextRankExp() const;
      bool gain( uint32_t amount );
      bool train( uint32_t line );
      bool feed( uint32_t item );
    };

    const Progress& progress() const { return m_progress; }
    void restore( Progress saved );
    bool learnBarding( Player& player, Db::Transaction& tx, uint16_t key );
    void onKill( Player& player, const BNpc& enemy, uint32_t baseExp, uint32_t chainBonus = 0 );
    bool train( Player& player, uint32_t line );
    bool feed( Player& player, uint32_t item );
    void sendStatus( Player& player, bool refreshTimer ) const;
    bool summon( Player& player );
    void handleCommand( Player& player, uint32_t command );
    void update( Player& player, uint64_t now );
    void leave( Player& player, Territory& zone );

    uint32_t actorId() const { return m_actorId; }
    bool active() const { return m_actorId != Common::INVALID_GAME_OBJECT_ID; }
    Command stance() const { return m_stance; }

  private:
    void syncSkills( Player& player ) const;
    void applyTraits( Player& player, BNpc& bird ) const;
    bool trySkill( Player& player, BNpc& bird, const BNpcPtr& target, uint64_t now );
    Progress m_progress;
    std::array< uint64_t, 12 > m_skillReady{};
    uint64_t m_nextSkill{ 0 };
    void spawn( Player& player, Territory& zone, uint64_t now );
    void withdraw( Player& player );
    uint32_t m_actorId{ Common::INVALID_GAME_OBJECT_ID };
    Command m_stance{ Withdraw };
    uint64_t m_expiresAt{ 0 };
    uint64_t m_pausedAt{ 0 };
    uint64_t m_nextUpdate{ 0 };
    uint64_t m_nextAttack{ 0 };
  };
}
