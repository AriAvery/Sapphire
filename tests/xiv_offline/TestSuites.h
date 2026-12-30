#pragma once

#include <array>
#include <Common.h>
#include <ForwardsZone.h>

namespace Sapphire::World::Tests
{
  bool testPlayerConditions( Entity::Player& player );
  bool testActionRules( Entity::Player& player, Entity::BNpc& target );
  bool testEncounterDefinitions();
  bool testEncounterInstances();
  bool testSubActors( Entity::BNpc& parent, Entity::Player& viewer );
  using Equipment = std::array< uint32_t, Common::SoulCrystal + 1 >;
  void equipAdventurer( Entity::Player& player, const Equipment& items );
  bool testRegionalQuests();
  bool testPostArr();
  bool testQuestBattles();
  bool simulateQuestBattles();
  enum class Coverage { Interaction, Timeline, Combat };
  void recordCoverage( uint32_t questId, Coverage check );
  bool auditQuests();
  bool testGridaniaQuests( Sapphire::Territory& territory );
  bool testInventory();
  bool testGilShops( Sapphire::Territory& territory );
  bool testStoryLayerSets();
  bool testJobUnlocks();
  bool testNavigation( Common::Vector3& start );
  bool testTravel();
  bool testDutyFinder( Entity::Player& player );
  bool testParty( const Common::Vector3& start );
}// namespace Sapphire::World::Tests
