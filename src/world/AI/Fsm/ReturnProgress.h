#pragma once

#include <Actor/BNpc.h>
#include <Navi/NaviProvider.h>

namespace Sapphire::World::AI::Fsm
{
  // Both return states ignore damage until the destination is reached.
  // A partial path can end on a different island and never report arrival.
  class ReturnProgress
  {
  public:
    void begin( Entity::BNpc& npc )
    {
      m_started = false;
      m_previous = npc.getInvincibilityType();
      npc.setInvincibilityType( Common::InvincibilityIgnoreDamage );
    }

    void finish( Entity::BNpc& npc ) const
    {
      if( npc.getInvincibilityType() == Common::InvincibilityIgnoreDamage )
        npc.setInvincibilityType( m_previous );
    }

    bool recover( Entity::BNpc& npc, Common::Navi::NaviProvider* nav,
                  const Common::Vector3& destination, uint64_t now )
    {
      if( !m_started )
      {
        m_started = true;
        m_start = m_lastMove = now;
        m_position = npc.getPos();
      }
      if( now - m_start < 60000 && nav && nav->isFalling( npc.getAgentId() ) )
      {
        m_lastMove = now;
        return false;
      }
      if( ( npc.getPos() - m_position ).lengthSq() > 0.25f )
      {
        m_position = npc.getPos();
        m_lastMove = now;
      }
      // Allow detours but bound both a standstill and an oscillating route.
      if( now - m_lastMove < 6000 && now - m_start < 60000 )
        return false;

      npc.setNaviIsPathing( false );
      if( !npc.hasFlag( Entity::Immobile ) )
      {
        const auto agent = nav ? nav->updateAgentPosition( npc.getAgentId(), destination, npc.getRadius(),
                                                           npc.getRunSpeed() ) : -1;
        npc.setAgentId( agent );
        npc.setPathingActive( agent != -1 );
        npc.warpTo( destination );
      }
      return true;
    }

  private:
    Common::InvincibilityType m_previous{ Common::InvincibilityNone };
    Common::Vector3 m_position{};
    uint64_t m_start{}, m_lastMove{};
    bool m_started{};
  };
}
