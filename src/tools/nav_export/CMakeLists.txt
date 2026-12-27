file( GLOB_RECURSE SOURCES
  *.cpp
  *.h
)

add_executable( nav_export ${SOURCES} )

add_executable( navigation_fall_tests EXCLUDE_FROM_ALL
  ../../../tests/NavigationFalls.cpp nav/TiledNavmeshGenerator.cpp
  nav/ext/ChunkyTriMesh.cpp nav/ext/MeshLoaderObj.cpp )
target_include_directories( navigation_fall_tests PRIVATE $<TARGET_PROPERTY:nav_export,INCLUDE_DIRECTORIES> )
target_link_libraries( navigation_fall_tests PRIVATE world Recast DetourTileCache )
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${SOURCES})
target_link_libraries( nav_export PRIVATE common Recast DetourTileCache )
target_include_directories( nav_export PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" )

# NOTE: This is for #include <datReader/xxx>
target_include_directories( nav_export PUBLIC 
	"${CMAKE_CURRENT_SOURCE_DIR}/../../deps"
	"${CMAKE_CURRENT_SOURCE_DIR}/../../../deps/recastnavigation/DebugUtils/Include"
	"${CMAKE_CURRENT_SOURCE_DIR}/../../../deps/recastnavigation/RecastDemo/Include"
)
