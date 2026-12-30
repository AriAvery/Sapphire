# Build the pinned Detour crowd with Sapphire's off-mesh traversal hook.
# Keep the Recast submodule untouched. Fail on incompatible upstream changes.
set(crowd_source "${CMAKE_CURRENT_SOURCE_DIR}/deps/recastnavigation/DetourCrowd/Source/DetourCrowd.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${crowd_source}")
file(READ "${crowd_source}" crowd_code)
function(crowd_replace before after)
  string(FIND "${crowd_code}" "${before}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "Review Detour crowd falling hook at ${before}")
  endif()
  string(REPLACE "${before}" "${after}" patched "${crowd_code}")
  set(crowd_code "${patched}" PARENT_SCOPE)
endfunction()
crowd_replace("#include \"DetourAlloc.h\"" "#include \"DetourAlloc.h\"\n#include \"FallMotion.h\"")
crowd_replace("ag->active = true;" "m_agentAnims[idx].active = false;\n\tag->active = true;")
# Skip quadratic avoidance sampling for stationary agents (Recast fe78fe18).
crowd_replace("if (ag->params.updateFlags & DT_CROWD_OBSTACLE_AVOIDANCE)"
              "if ((ag->params.updateFlags & DT_CROWD_OBSTACLE_AVOIDANCE) && ag->desiredSpeed > 0.0001f)")
crowd_replace("const float triggerRadius = ag->params.radius*2.25f;"
              "const float triggerRadius = dtMin(0.45f, ag->params.radius*2.25f);")
crowd_replace("anim->tmax = (dtVdist2D(anim->startPos, anim->endPos) / ag->params.maxSpeed) * 0.5f;"
              "anim->tmax = traversalTime(*ag, *anim);")
crowd_replace("anim->t += dt;" "anim->t += dt;\n\t\tif (advanceFall(*ag, *anim)) continue;")
get_target_property(crowd_sources DetourCrowd SOURCES)
list(REMOVE_ITEM crowd_sources Source/DetourCrowd.cpp)
set(patched_crowd "${CMAKE_CURRENT_BINARY_DIR}/DetourCrowdSapphire.cpp")
file(CONFIGURE OUTPUT "${patched_crowd}" CONTENT "${crowd_code}" @ONLY)
set_property(TARGET DetourCrowd PROPERTY SOURCES "${crowd_sources};${patched_crowd}")
target_include_directories(DetourCrowd PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/common/Navi")

# For an inter-tile one-way link Detour allocates two links for the
# departure. Both are consumed by baseOffMeshLinks. The source tile
# must also hold the outgoing edge to the landing in the other tile.
set(builder "${CMAKE_CURRENT_SOURCE_DIR}/deps/recastnavigation/Detour/Source/DetourNavMeshBuilder.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${builder}")
file(READ "${builder}" builder_code)
string(REPLACE "offMeshConLinkCount*2;" "offMeshConLinkCount*2 + storedOffMeshConCount;"
       patched_builder_code "${builder_code}")
if(patched_builder_code STREQUAL builder_code)
  message(FATAL_ERROR "Review Detour cross-tile fall link capacity")
endif()
get_target_property(detour_sources Detour SOURCES)
list(REMOVE_ITEM detour_sources Source/DetourNavMeshBuilder.cpp)
set(patched_builder "${CMAKE_CURRENT_BINARY_DIR}/DetourNavMeshBuilderSapphire.cpp")
file(CONFIGURE OUTPUT "${patched_builder}" CONTENT "${patched_builder_code}" @ONLY)
set_property(TARGET Detour PROPERTY SOURCES "${detour_sources};${patched_builder}")
