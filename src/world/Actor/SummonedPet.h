#pragma once

#include <Common.h>
#include "ForwardsZone.h"
#include <array>

namespace Sapphire::Entity
{
  // 3.3 Pet rows. Orders and movement are independent of the battle chocobo.
  class SummonedPet
  {
  public:
    enum Kind : uint8_t { None, Emerald, Topaz, Ifrit, Titan, Garuda, Eos, Selene, Rook, Bishop };
    enum Order : uint8_t { Away = 1, Heel, Place, Stay, Guard, Steady, Sic, Obey };

    static Kind identify( const BNpc& actor );
    static Kind select( Player& owner, uint32_t spell );
    Kind kind() const { return m_kind; }
    bool turret() const { return m_kind == Rook || m_kind == Bishop; }
    void deploy( Player& owner, uint32_t spell, const Common::Vector3& point );
    void aim( uint64_t id ) { if( turret() ) m_target = id; }
    uint32_t actorId() const { return m_actor; }
    BNpcPtr actor( Player& owner ) const;
    bool canCast( Player& owner, uint32_t spell, const CharaPtr& target ) const;
    void execute( Player& owner, uint32_t spell, const CharaPtr& target );
    bool command( Player& owner, uint32_t key, uint64_t target, const Common::Vector3* point = nullptr );
    void update( Player& owner, uint64_t now );
    void leave( Player& owner, Territory& zone );
    void dismiss( Player& owner );
    void hotbar( Player& owner ) const;

  private:
    void spawn( Player& owner, Territory& zone );
    void updateTurret( Player& owner, BNpc& pet, uint64_t now );
    bool use( Player& owner, BNpc& pet, Chara& target, uint8_t key, uint64_t now );
    Kind m_kind{ None };
    uint32_t m_actor{ Common::INVALID_GAME_OBJECT_ID };
    uint16_t m_spell{};
    uint8_t m_motion{}, m_response{}, m_tactics{ Sic };
    Common::Vector3 m_destination{};
    uint64_t m_target{ Common::INVALID_GAME_OBJECT_ID64 };
    uint8_t m_pending{};
    uint64_t m_pendingTarget{}, m_pendingUntil{}, m_nextUpdate{}, m_nextSkill{};
    std::array< uint64_t, 40 > m_recasts{};
  };
}
