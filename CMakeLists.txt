cmake_minimum_required(VERSION 3.25)

project(LavaEngine
        VERSION 0.14.0
        LANGUAGES CXX
)

option(
        LAVAENGINE_INSTALL
        "Generate install and packaging rules for the LavaEngine SDK"
        ${PROJECT_IS_TOP_LEVEL}
)

include(GNUInstallDirs)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set_property(
        CACHE CMAKE_BUILD_TYPE
        PROPERTY STRINGS Debug Release RelWithDebInfo MinSizeRel
)

option(
        LAVAENGINE_ENABLE_LTO
        "Enable link-time optimization for Release builds"
        ON
)

option(
        LAVAENGINE_BUILD_LAVAC
        "Build the lavac inspector tool"
        ON
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Vulkan REQUIRED)
find_program(GLSLC_EXECUTABLE glslc REQUIRED)
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

# Dependencies

if(LAVAENGINE_INSTALL)
    set(GLFW_INSTALL ON CACHE BOOL "" FORCE)
else()
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
endif()

set(GLFW_LIBRARY_TYPE SHARED CACHE STRING "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
add_subdirectory(external/glfw-3.5.1)

set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(external/glm)

set(IMGUI_DIR
        ${CMAKE_CURRENT_SOURCE_DIR}/external/imgui
)

# LavaVK

add_subdirectory(LavaVK)

# LavaEngine

add_library(LavaEngine SHARED
        include/LavaEngine/Application.hpp

        include/LavaEngine/Window.hpp
        src/Window.cpp

        include/LavaEngine/Container.hpp
        src/Container.cpp

        include/LavaEngine/Module.hpp
        src/Module.cpp

        include/LavaEngine/Resource.hpp
        src/Resource.cpp

        include/LavaEngine/Scheduler.hpp
        src/Scheduler.cpp

        include/LavaEngine/JobMarket.hpp
        src/JobMarket.cpp

        include/LavaEngine/WorkerPool.hpp
        src/WorkerPool.cpp

        include/LavaEngine/TaskGroup.hpp
        src/TaskGroup.cpp

        include/LavaEngine/EventBus.hpp

        include/LavaEngine/Framework.hpp

        include/LavaEngine/Frameworks.hpp

        include/LavaEngine/Logger.hpp
        src/Logger.cpp

        include/LavaEngine/InputHandler.hpp
        src/InputHandler.cpp

        include/LavaEngine/Interface.hpp

        include/LavaEngine/built-ins/modules/GraphicalInterface/GraphicalInterface.h
        src/built-ins/modules/GraphicalInterface/GraphicalInterface.cpp

        include/LavaEngine/built-ins/modules/MeshLoader/MeshLoader.h
        src/built-ins/modules/MeshLoader/MeshLoader.cpp

        include/LavaEngine/built-ins/containers/MeshManager/MeshManager.h
        src/built-ins/containers/MeshManager/MeshManager.cpp

        external/tinyobjloader/tiny_obj_loader.cpp
        external/tinyobjloader/tiny_obj_loader.h

        include/LavaEngine/built-ins/resource/Mesh/Mesh.h
        src/built-ins/resource/Mesh/Mesh.cpp

        include/LavaEngine/built-ins/containers/Camera/Camera.h

        ${IMGUI_DIR}/imgui.cpp
        ${IMGUI_DIR}/imgui_draw.cpp
        ${IMGUI_DIR}/imgui_tables.cpp
        ${IMGUI_DIR}/imgui_widgets.cpp
        ${IMGUI_DIR}/imgui_demo.cpp


        ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
        ${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp
)

target_include_directories(LavaEngine
        PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/external/glm>
        $<BUILD_INTERFACE:${IMGUI_DIR}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>

        PRIVATE
        ${IMGUI_DIR}/backends
        ${CMAKE_CURRENT_SOURCE_DIR}/external/tinyobjloader
)

target_link_libraries(LavaEngine
        PUBLIC
        LavaVK
        glfw
        Threads::Threads
)

add_library(LavaEngine::LavaEngine ALIAS LavaEngine)

if(LAVAENGINE_ENABLE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(
            RESULT LAVAENGINE_IPO_SUPPORTED
            OUTPUT LAVAENGINE_IPO_OUTPUT
            LANGUAGES CXX
    )

    if(LAVAENGINE_IPO_SUPPORTED)
        set_target_properties(
                LavaVK LavaEngine
                PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE
        )
    else()
        message(STATUS "LTO disabled: ${LAVAENGINE_IPO_OUTPUT}")
    endif()
endif()

# Install and package

if(LAVAENGINE_INSTALL)
    include(CMakePackageConfigHelpers)

    set_target_properties(LavaEngine PROPERTIES
            INSTALL_RPATH "$ORIGIN"
    )

    install(
            TARGETS LavaEngine
            EXPORT LavaEngineTargets
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
            INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )

    install(
            DIRECTORY include/
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )

    install(
            DIRECTORY external/glm/glm/
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/glm
            PATTERN "CMakeLists.txt" EXCLUDE
    )

    install(
            EXPORT LavaEngineTargets
            FILE LavaEngineTargets.cmake
            NAMESPACE LavaEngine::
            DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/LavaEngine
    )

    configure_package_config_file(
            cmake/LavaEngineConfig.cmake.in
            ${CMAKE_CURRENT_BINARY_DIR}/LavaEngineConfig.cmake
            INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/LavaEngine
    )

    write_basic_package_version_file(
            ${CMAKE_CURRENT_BINARY_DIR}/LavaEngineConfigVersion.cmake
            VERSION ${PROJECT_VERSION}
            COMPATIBILITY SameMajorVersion
    )

    install(
            FILES
            ${CMAKE_CURRENT_BINARY_DIR}/LavaEngineConfig.cmake
            ${CMAKE_CURRENT_BINARY_DIR}/LavaEngineConfigVersion.cmake
            DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/LavaEngine
    )

    install(
            FILES README.md LICENSE ACKNLOWLEDGEMENTS.md
            DESTINATION ${CMAKE_INSTALL_DOCDIR}
    )

    set(CPACK_PACKAGE_NAME "LavaEngine")
    set(CPACK_PACKAGE_VENDOR "Ranveer")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "LavaEngine game framework SDK")
    set(CPACK_PACKAGE_FILE_NAME
            "LavaEngine-${PROJECT_VERSION}-Linux-${CMAKE_SYSTEM_PROCESSOR}"
    )
    set(CPACK_GENERATOR "TGZ")
    set(CPACK_RESOURCE_FILE_LICENSE
            "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
    )

    include(CPack)
endif()

# lavac

if(LAVAENGINE_BUILD_LAVAC)
    add_subdirectory(lavac)
endif()

# Tests

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()