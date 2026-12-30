add_executable( xiv_offline_tests
  main.cpp
  TestSuites.h
  ActionTests.cpp
  BattleSimulation.cpp
  QuestAudit.cpp
  ConditionTests.cpp
  DutyFinderTests.cpp
  EncounterTests.cpp
  FateSmokeTest.cpp
  FateSmokeTest.h
  InventoryTests.cpp
  ShopTests.cpp
  NavigationTests.cpp
  PartyTests.cpp
  PostArrTests.cpp
  QuestTests.cpp
  RegionalQuestTests.cpp
)

target_include_directories( xiv_offline_tests PRIVATE
  "${CMAKE_SOURCE_DIR}/src"
  "${CMAKE_SOURCE_DIR}/src/xiv_offline"
)
target_link_libraries( xiv_offline_tests PRIVATE world )
add_dependencies( xiv_offline_tests runtime_scripts )
set_target_properties( xiv_offline_tests PROPERTIES
  ENABLE_EXPORTS ON
  WINDOWS_EXPORT_ALL_SYMBOLS ON
)
