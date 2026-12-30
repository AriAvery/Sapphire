#include "TestSuites.h"
#include <cstdlib>
#include "SimulationClock.h"
#include "FateSmokeTest.h"

#include <Logging/Logger.h>
#include <Service.h>
#include <xiv_offline/OfflineMode.h>

#include "Manager/TerritoryMgr.h"
#include "Quest/Quest.h"
#include "Territory/Territory.h"
#include "WorldServer.h"

using namespace Sapphire;
using namespace Sapphire::World;

namespace
{
  bool testQuestClientData()
  {
    const auto fail = []( const char* what )
    {
      Logger::error( "Quest client data check failed: {0}", what );
      return false;
    };

    {
      Quest quest( static_cast< uint16_t >( 65856 - 65536 ), 2, 0 );
      quest.setUI8CL( 4 );
      quest.setUI8AH( 2 );
      if( quest.getClientQuestData().b.UI8CL != 2 || quest.getUI8CL() != 4 )
        return fail( "Way Down in the Hole legacy cookie count" );
    }

    {
      Quest quest( static_cast< uint16_t >( 66606 - 65536 ), 255, 0 );
      quest.setUI8BL( 1 );
      const auto client = quest.getClientQuestData();
      if( client.b.UI8BH != 1 || client.b.UI8BL != 1 || quest.getUI8BH() != 0 )
        return fail( "Double Dragoon projection or raw mutation" );

      Quest other( static_cast< uint16_t >( 66606 - 65536 ), 1, 0 );
      other.setUI8BH( 5 );
      other.setUI8BL( 1 );
      const auto otherClient = other.getClientQuestData();
      if( otherClient.b.UI8BH != 5 || otherClient.b.UI8BL != 1 )
        return fail( "Double Dragoon non-255 sequence changed" );
    }

    {
      Quest quest( static_cast< uint16_t >( 66711 - 65536 ), 1, 0 );
      quest.setUI8AL( 1 );
      quest.setUI8F( 0x40 ); // bit8 index 2 / site 2 done
      const auto client = quest.getClientQuestData();
      if( client.b.UI8AL != 0 || client.b.UI8BH != 1 || quest.getUI8AL() != 1 )
        return fail( "The Price of Principles site projection" );
    }

    for( unsigned mask = 0; mask < 8; ++mask )
    {
      const uint8_t sites = static_cast< uint8_t >(
        ( ( mask & 1 ) ? 0x80 : 0 ) |
        ( ( mask & 2 ) ? 0x40 : 0 ) |
        ( ( mask & 4 ) ? 0x20 : 0 ) );
      Quest quest( static_cast< uint16_t >( 66613 - 65536 ), 1, 0 );
      quest.setUI8F( sites );
      const auto client = quest.getClientQuestData();
      if( client.b.UI8CH != ( ( mask & 1 ) ? 0 : 1 ) ||
          client.b.UI8CL != ( ( mask & 2 ) ? 0 : 1 ) ||
          client.b.UI8DH != ( ( mask & 4 ) ? 0 : 1 ) )
        return fail( "The Blood Must Flow usable bottles" );
    }

    {
      Quest quest( static_cast< uint16_t >( 66996 - 65536 ), 2, 0 );
      quest.setUI8AL( 3 );
      quest.setUI8BH( 2 );
      const auto client = quest.getClientQuestData();
      if( client.b.UI8BH != 5 || client.b.UI8AL != 3 || quest.getUI8AL() != 3 || quest.getUI8BH() != 2 )
        return fail( "Brave New Companions remaining deliveries or raw mutation" );
    }

    Logger::info( "Quest client data checks passed" );
    return true;
  }

  bool runTests()
  {
    using namespace Sapphire::World::Tests;

    if( std::getenv( "XIV_TRAVEL_TEST_ONLY" ) )
      return testTravel();

    if( std::getenv( "XIV_ARR_LATE_TEST_ONLY" ) )
      return testEncounterInstances();

    if( std::getenv( "XIV_CASTRUM_TEST_ONLY" ) || std::getenv( "XIV_SASTASHA_HARD_TEST_ONLY" ) || std::getenv( "XIV_QARN_HARD_TEST_ONLY" ) )
      return testEncounterInstances() && testParty( {} );

    if( std::getenv( "XIV_INVENTORY_TEST_ONLY" ) )
      return testInventory();

    if( std::getenv( "XIV_FATE_TEST_ONLY" ) )
    {
      auto shroud = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByTypeId( 148 );
      return shroud && Manager::FateSmokeTest::run( *shroud );
    }

    if( std::getenv( "XIV_HW_MSQ_TEST_ONLY" ) )
      return testEncounterInstances() && testQuestBattles() && testJobUnlocks();

    if( std::getenv( "XIV_QUEST_BATTLE_TEST_ONLY" ) )
      return testQuestBattles() && testJobUnlocks();

    if( std::getenv( "XIV_QUEST_SIMULATION_TEST_ONLY" ) )
      return simulateQuestBattles() && auditQuests();

    if( std::getenv( "XIV_POST_ARR_ONLY" ) )
      return testPostArr();

    if( std::getenv( "XIV_FC_TEST_ONLY" ) || std::getenv( "XIV_ACTION_TEST_ONLY" ) )
    {
      Logger::info( "Running focused party checks" );
      Common::Vector3 start{};
      return testNavigation( start ) && testParty( start );
    }

    Logger::info( "Testing quest client data" );
    if( !testQuestClientData() )
      return false;

    Logger::info( "Testing encounter definitions and instances" );
    if( !testEncounterDefinitions() || !testEncounterInstances() )
      return false;

    if( std::getenv( "XIV_SERVER_PATH_TEST_ONLY" ) )
    {
      auto shroud = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByTypeId( 148 );
      return shroud && Manager::FateSmokeTest::run( *shroud );
    }

    Logger::info( "Testing quest battles and resets" );
    if( !testQuestBattles() )
      return false;

    Logger::info( "Testing Central Shroud FATEs and Gridania quests" );
    auto pZone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByTypeId( 148 );
    if( !pZone || !Manager::FateSmokeTest::run( *pZone ) || !testGridaniaQuests( *pZone ) || !testGilShops( *pZone ) )
      return false;

    // The restart test in testGridaniaQuests needs a cold Lotus Stand.
    // The post-ARR story visits it and creates the private territory.
    if( !testPostArr() )
      return false;

    Logger::info( "Testing inventory destinations" );
    if( !testInventory() )
      return false;

    Logger::info( "Testing companion navigation and party behavior" );
    Common::Vector3 start{};
    return testNavigation( start ) && testParty( start ) && simulateQuestBattles() && auditQuests();
  }
}// namespace

int main( int32_t argc, char* argv[] )
{
  Common::Service< Common::Util::TimeSource >::set< Tests::SimulationClock >();
  Logger::init( "log/xiv_offline_tests" );
  if( !Common::isOfflineSession() )
  {
    Logger::error( "Run test.cmd to initialize the offline test environment" );
    return 1;
  }

  auto pServer = std::make_shared< WorldServer >( "world.ini" );
  Common::Service< WorldServer >::set( pServer );
  pServer->init( argc, argv );
  if( !pServer->isRunning() )
    return 1;

  bool passed = false;
  try
  {
    passed = runTests();
  } catch( const std::exception& e )
  {
    Logger::error( "Exception during offline tests: {0}", e.what() );
  }

  pServer->shutdown();
  if( !passed )
  {
    Logger::error( "XIV Offline tests failed" );
    return 2;
  }

  Logger::info( "XIV Offline tests passed" );
  return 0;
}
