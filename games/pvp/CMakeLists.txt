# PvP client (binary: game) and headless authoritative server.
file(GLOB PVP_PRACTICE CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/practice/*.cpp)
add_executable(pvp main.cpp ${PVP_PRACTICE})
target_include_directories(pvp PRIVATE practice)
target_link_libraries(pvp PRIVATE engine)
set_target_properties(pvp PROPERTIES OUTPUT_NAME game)

add_executable(server server/server_main.cpp server/server_fire.cpp server/server_rewind.cpp)
target_link_libraries(server PRIVATE engine_core)
