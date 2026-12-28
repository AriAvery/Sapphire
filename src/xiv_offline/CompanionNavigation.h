#pragma once

#include <array>
#include <functional>
#include <memory>
#include <vector>

#include "CompanionReactions.h"
#include "GroundMesh.h"
#include <Navi/NaviProvider.h>
#include "OfflineRoster.h"
#include "Action/Positionals.h"

namespace Sapphire::World
{
  namespace Action
  {
    class Action;
  }

  class CompanionNavigation
  {
    friend class CompanionNavigationTest;

    using Position = Common::Vector3;
    static constexpr float companionRadius = 0.36f;

  public:
    struct Region
    {
      enum class Rule { StayInside, StayOutside, BreakSight };
      Rule rule;
      Position center;
      float radius;
      uint64_t marked{ 0 };
      std::function< bool( const Position& ) > contains{};
      uint64_t onlyActor{ 0 };
    };

    struct Obstacle {
      Position center;
      float radius;
    };

  private:
    struct Agent {
      int id = -1;
      uint64_t nextPlan = 0;
      uint64_t moveAt = 0;
      uint64_t lastProgress = 0;
      Position goal{};
      Position anchor{};
      Position progressPoint{};
      Position lastPosition{};
      bool hasPosition = false;
      bool moving = false;
      bool stopPending = false;
      bool replan = false;
      bool tanking = false;
      Action::Facing facing = Action::Facing::Any;
      float rotation = 0.f;
      uint32_t focusId = 0;
      bool evading = false;
      Position escape{};
      float pace = 7.5f;
      float targetDistance = 0.f;
      float targetRadius = 0.f;
      int spacing = 0;
    };

    CompanionReactions m_departures;
    std::array< Agent, Common::OfflineRoster::suggestions.size() > m_agents{};
    std::shared_ptr< Common::Navi::NaviProvider > m_pNaviProvider;
    // Share the territory mesh, but never let Detour resolve a companion collision by moving a BNpc.
    std::unique_ptr< dtCrowd > m_pCrowd;
    std::vector< Obstacle > m_obstacles;
    std::vector< std::weak_ptr< Action::Action > > m_hazards;
    std::array< uint64_t, Common::OfflineRoster::suggestions.size() > m_actorIds{};
    std::vector< Region > m_regions;
    bool hasHazards() const { return !m_hazards.empty() || !m_regions.empty(); }
    bool unsafe( const Position& position, size_t slot ) const;
    bool entersHazard( const Position& from, const Position& to, size_t slot ) const;
    uint64_t m_lastUpdate = 0;
    Common::Navi::GroundMesh m_ground;
    dtNavMeshQuery m_query;
    dtQueryFilter m_filter = Common::Navi::queryFilter();
    uint64_t m_revision{ 0 };
    bool m_ready = false;

    bool addAgent( size_t slot, const Position& start );
    dtPolyRef project( const Position& point, Position& result ) const;
    Position getPosition( int id ) const;
    bool airborne( const Agent& agent ) const;
    bool blocked( const Position& from, const Position& to ) const;
    void advance( float seconds );
    bool followGround( Agent& agent, const Position& surface, Position& position ) const;
    bool chooseGoal( size_t slot, const Position& anchor, const Position& from, const Position& owner,
                     float targetDistance, Position& result ) const;

  public:
    explicit CompanionNavigation( std::shared_ptr< Common::Navi::NaviProvider > pProvider );
    CompanionNavigation( const CompanionNavigation& ) = delete;
    CompanionNavigation& operator=( const CompanionNavigation& ) = delete;

    bool place( size_t slot, const Position& origin, const Position& point, Position& position );
    Position placeAtStart( size_t slot, const Position& center, float radius );
    bool regroup( size_t slot, const Position& owner, Position& position );
    bool walkTo( size_t slot, const Position& point, float speed, Position& destination );
    bool sample( size_t slot, Position& position );
    void remove( size_t slot );
    void stop( size_t slot );
    bool isFalling( size_t slot ) const { return airborne( m_agents.at( slot ) ); }
    float getSpeed( size_t slot ) const;
    void update( uint64_t tickCount, std::vector< Obstacle > obstacles,
                 std::vector< std::weak_ptr< Action::Action > > hazards = {} );
    void setActorId( size_t slot, uint64_t id ) { m_actorIds.at( slot ) = id; }
    void setRegions( std::vector< Region > regions ) { m_regions = std::move( regions ); }
    bool planEscape( size_t slot, const Position& position );
    bool evade( size_t slot, const Position& position )
    {
      Position destination;
      return planEscape( slot, position ) && walkTo( slot, m_agents[ slot ].escape, 6.f, destination );
    }
    bool step( size_t slot, uint64_t tickCount, const Position& owner, const Position& focus, float targetDistance,
               Position& position, int spacing = 0, float targetRadius = 0.f, bool tanking = false,
               Action::Facing facing = Action::Facing::Any, float rotation = 0.f, bool mounted = false, uint32_t focusId = 0 );
    bool hasClearPath( const Position& start, const Position& end ) const;
    bool hasLineOfSight( const Position& start, const Position& end, uint32_t targetId = 0 ) const;
  };
}// namespace Sapphire::World
