#pragma once

#include <filesystem>
#include <map>
#include <set>

#include "CompanionCombat.h"
#include "CompanionGear.h"
#include "CompanionNavigation.h"
#include "OfflineRoster.h"
#include "Network/PacketWrappers/MoveActorPacket.h"

namespace Sapphire::World::OfflinePartyDetail
{
  namespace OfflineRoster = Common::OfflineRoster;

  constexpr uint32_t FIRST_COMPANION_ID = 0x1fff0000;

  enum class TravelMode
  {
    Follow,
    WaitInTown,
    StayOutside
  };

  struct Companion {
    Entity::PlayerPtr pActor;
    CompanionGear gear;
    uint64_t nextAction = 0;
    uint64_t nextSwing = 0;
    uint64_t knockbackUntil = 0;
    std::weak_ptr< Entity::BNpc > pAttackTarget;
    uint64_t attackAt = 0;
    uint64_t nextAttackCheck = 0;
    uint64_t assistSince = 0;
    CompanionCombat::Recasts recasts;
    uint64_t raisePendingUntil = 0;
    uint64_t returnAt = 0;
    std::weak_ptr< Entity::Chara > pCastTarget;
    bool combatCast = false;
    uint16_t buffStatus = 0;
    uint64_t buffPendingUntil = 0;
    uint64_t nextGuard = 0;
    uint64_t shieldUntil = 0;
    uint32_t shield = 0;
    bool visible = false;
    bool teleportOnSpawn = false;
    uint64_t departureUntil = 0;

    void finishDeparture( Entity::Player& owner, uint32_t actorId );
    void cancelCast();
    void leaveCombat();
    void detach();
    void clearEffects();
  };

  struct GuestParty {
    OfflineRoster::Lineup members{};
    std::array< uint16_t, OfflineRoster::suggestions.size() > identities{};
  };
  bool matchGuests( Entity::Player& owner, GuestParty& guests, unsigned tanks, unsigned healers, unsigned damage, unsigned level );
  void rememberGuests( Entity::Player& owner, const GuestParty& guests );

  struct Roster {
    bool matchRequested = false;
    bool guestsActive = false;
    GuestParty guests;
    std::weak_ptr< Entity::Player > pOwner;
    std::array< Companion, OfflineRoster::suggestions.size() > companions{};
    OfflineRoster::Lineup lineup{};
    std::unique_ptr< CompanionNavigation > pNavigation;
    uint64_t nextUpdate = 0;
    uint64_t nextRosterCheck = 0;
    std::filesystem::file_time_type lineupTime{};
    uint64_t party = 0;
    uint32_t territory = 0;
    TravelMode travel = TravelMode::StayOutside;
    Common::Vector3 waitingPoint{};
    bool navigationPending = false;
    bool raiseOffered = false;
    bool loaded = false;
    uint8_t ownerLevel = 0;
    uint8_t syncedLevel = 0;
    bool inDuty = false;
    uint8_t dutySlots = 0;
    uint8_t reservedSlots = 0;
  };

  using PartyRosters = std::map< uint64_t, Roster >;
  extern PartyRosters& rosters;
  extern std::string partyFolder;
  const char* loginMessage( const OfflineRoster::Lineup& lineup );
  OfflineRoster::Parties readParties( uint64_t characterId );

  std::shared_ptr< Network::Packets::WorldPackets::Server::MoveActorPacket >
  moveCompanion( Entity::Player& member, const Common::Vector3& dest, float speed );
  bool inActionRange( const Entity::Player& member, const Entity::Chara& target, float reach,
                      const CompanionNavigation& navigation );
  bool isCombat( int job );
  void persist( const std::string& path, const std::string& text );
}// namespace Sapphire::World::OfflinePartyDetail
