#pragma once

#include <array>
#include <set>
#include <map>
#include <Encounter/Encounter.h>

namespace Sapphire::World
{
  struct Fate {
    static constexpr float InteractionRange = 6.f;
    enum CollectionScene : uint16_t
    {
      Dialogue = 1,
      Request = 2,
      Introduction = 3
    };

    // A context exists from CreateFate until RemoveFate. Acknowledgement,
    // contribution and level sync all belong to that same player and run.
    struct Participant {
      bool initialized{ false };
      bool synced{ false };
      bool prompted{ false };
      uint64_t credit{ 0 };
      uint8_t itemCount{ 0 };
      uint64_t nextPickup{ 0 };
      uint32_t pickupTarget{ 0 };
      std::array< uint32_t, Encounter::FateCollectionDefinition::HistorySize > recent{};
    };

    Encounter::EncounterDefinition definition;
    Encounter::EncounterPtr pEncounter;
    std::map< uint32_t, Participant > participants;
    std::set< uint32_t > defeated;
    std::map< uint32_t, Entity::EventObjectPtr > objects;
    uint8_t stackMax{ 0 };
    size_t previousContributors{ 0 };
    uint64_t nextStart{ 0 };
    uint64_t started{ 0 };
    uint64_t startEpoch{ 0 };
    uint64_t finished{ 0 };
    uint64_t deliveryDeadline{ 0 };
    uint64_t escortDeadline{ 0 };
    uint32_t escortWaypoint{ 0 };
    uint32_t completed{ 0 };
    uint8_t progress{ 0 };
    uint8_t defenseTotal{ 0 };
    uint8_t defenseRemaining{ 0 };
    bool failed{ false };
    Common::FateStatus status{ Common::FateStatus::Inactive };

    const Encounter::FateDefinition& config() const { return definition.fate; }
    Encounter::EncounterDefinition definitionForRun() const;
    bool inRange( const Entity::Player& player ) const;
    bool overlaps( const Fate& other ) const;
    bool isInitialized( uint32_t playerId ) const;
    bool isOpen( uint64_t time ) const;
    bool hasExpired( uint64_t time ) const;
    bool canInteract( const Entity::Player& player, uint64_t time ) const;
    Entity::BNpcPtr getStarter( const Entity::Player& player ) const;

    void updateObjective( uint64_t time );
    void onDeath( Entity::BNpc& npc, uint64_t time );
    void reward( Entity::Player& player, uint64_t credit ) const;

    void spawnCollection();
    void clearCollection();
    void openDialogue( Entity::Player& player, uint32_t actorId );
    void onTalk( Entity::Player& player, uint32_t actorId );
    bool canCollect( const Entity::Player& player, uint32_t actorId, uint64_t time ) const;
    void collect( Entity::Player& player, uint32_t actorId, uint64_t time );
    bool deliver( Entity::Player& player, uint32_t actorId, uint32_t item, uint32_t quantity, uint64_t time );

  private:
    bool receiveItem( Entity::Player& player, uint32_t amount );
    void advance( uint32_t amount, uint64_t time );
    void setProgress( uint8_t percent );
    void sendProgress() const;
  };
}// namespace Sapphire::World
