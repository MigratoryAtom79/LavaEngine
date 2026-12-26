cmake_minimum_required(VERSION 3.25)

project(lavac
        VERSION 0.0.1
        LANGUAGES CXX
)



add_executable(lavac
        src/main.cpp
        inspector/src/Inspector.h
        src/lavac.h
        ${IMGUI_DIR}/misc/cpp/imgui_stdlib.cpp
        external/toml.hpp
        src/Project.cpp
        src/Project.hpp
        src/BuildSystem.cpp
        src/BuildSystem.hpp
        src/EmbeddedGame.cpp
        src/EmbeddedGame.hpp
)

target_include_directories(lavac PRIVATE
        ${IMGUI_DIR}
        ${IMGUI_DIR}/backends
        ${IMGUI_DIR}/misc/cpp
)

target_link_libraries(lavac PRIVATE
        LavaEngine
)

if(LAVAENGINE_INSTALL)
    set_target_properties(lavac PROPERTIES
            INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}"
    )

    install(
            TARGETS lavac
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()