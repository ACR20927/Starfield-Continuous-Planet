cmake_minimum_required(VERSION 3.30)
project(customlanding VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_THREAD_PREFER_PTHREAD OFF)

# Force _ITERATOR_DEBUG_LEVEL=0 globally to match CommonLibSF (avoids LNK2038)
add_compile_definitions(_ITERATOR_DEBUG_LEVEL=0)

# 引用 continuousplanet 的 external 依赖 (避免 junction 兼容性问题)
set(EXTERNAL_DIR "D:/steam/steamapps/common/Starfield/continuousplanet/external")

# spdlog (local source)
add_subdirectory("${EXTERNAL_DIR}/spdlog" "${CMAKE_CURRENT_BINARY_DIR}/_deps/spdlog-build")
target_compile_definitions(spdlog PRIVATE _ITERATOR_DEBUG_LEVEL=0)

file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/spdlog-config/spdlogConfig.cmake" [[
if(NOT TARGET spdlog::spdlog)
    add_library(spdlog::spdlog ALIAS spdlog)
endif()
]])
set(spdlog_DIR "${CMAKE_CURRENT_BINARY_DIR}/spdlog-config")

# CommonLibSF (local source)
set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON)
add_subdirectory("${EXTERNAL_DIR}/CommonLibSF" "${CMAKE_CURRENT_BINARY_DIR}/_deps/CommonLibSF-build")

install(TARGETS spdlog
    EXPORT CommonLibSF-targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# Plugin DLL
add_library(${PROJECT_NAME} SHARED
    src/main.cpp
    src/LandingHook.cpp
    src/ConsoleCommands.cpp
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    CommonLibSF::CommonLibSF
)

target_compile_options(${PROJECT_NAME} PRIVATE
    /GS- /Gy /utf-8
)

set_target_properties(${PROJECT_NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}/build/Release"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/build/Debug"
)
