# Lost Kingdoms for PC. Needs your own disc: -DGAME_ISO=<an .iso, a .ciso, or the folder of an
# extracted disc>. See README.md.
cmake_minimum_required(VERSION 3.20)
project(lostkingdoms1 C CXX)
if(WIN32)
  enable_language(RC)
  # The runtime's VR frontend: not used here.
  set(GCN_OPENXR OFF CACHE BOOL "Build the desktop executable's OpenXR frontend (--vr)")
endif()
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_subdirectory(gcn-recomp)
gcn_add_game(NAME lostkingdoms1 TITLE "Lost Kingdoms" LABEL "Lost Kingdoms" DISC_ID GRNE52
  DOL_SHA1 ff86f89f9386fd817501524792958cca25c9b5e1
  SYMBOLS ${CMAKE_SOURCE_DIR}/analysis/symbols.txt TABLES ${CMAKE_SOURCE_DIR}/recomp FPS 30
  SHADER_KEYS ${CMAKE_SOURCE_DIR}/shader_keys.bin
  SOURCES ${CMAKE_SOURCE_DIR}/src/glue.cpp ${CMAKE_SOURCE_DIR}/src/disc.cpp)

# It finds, checks or asks for the player's own disc (src/disc.cpp).
if(TARGET lostkingdoms1)
  target_compile_definitions(lostkingdoms1 PRIVATE GCN_PICK_DISC)
  if(WIN32)
    target_sources(lostkingdoms1 PRIVATE app/app.rc)
    target_link_libraries(lostkingdoms1 PRIVATE comdlg32)
    target_link_options(lostkingdoms1 PRIVATE -mwindows)
  endif()
endif()
if(TARGET lostkingdoms1_bench)
  set_target_properties(lostkingdoms1_bench PROPERTIES EXCLUDE_FROM_ALL ON)
endif()

# Custom cards and characters (src/custom.h, src/person.h), with the library that makes them,
# which is the creator's: https://github.com/HallowSL/Lost-Kingdoms-Creator
file(GLOB kit ${CMAKE_SOURCE_DIR}/kit/*.cpp)
add_library(lkkit STATIC ${kit})
target_compile_features(lkkit PUBLIC cxx_std_20)
target_include_directories(lkkit PUBLIC ${CMAKE_SOURCE_DIR}/kit)
foreach(t lostkingdoms1 lostkingdoms1_bench)
  if(TARGET ${t})
    target_link_libraries(${t} PRIVATE lkkit)
  endif()
endforeach()
