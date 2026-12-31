cmake_minimum_required(VERSION 3.18)  # SOURCE_SUBDIR below needs 3.18
project(shellm VERSION 0.3.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Visual Studio picks the configuration at build time (--config Release)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# md4c: small CommonMark parser (MIT). Only its one source file is compiled, so
# SOURCE_SUBDIR points nowhere to skip md4c's own CMakeLists.txt.
include(FetchContent)
FetchContent_Declare(md4c
  GIT_REPOSITORY https://github.com/mity/md4c.git
  GIT_TAG        release-0.5.2
  GIT_SHALLOW    TRUE
  SOURCE_SUBDIR  none)
FetchContent_MakeAvailable(md4c)
add_library(md4c STATIC ${md4c_SOURCE_DIR}/src/md4c.c)
target_include_directories(md4c PUBLIC ${md4c_SOURCE_DIR}/src)

# Platform source selection
if(WIN32)
  set(PX_PLATFORM src/platform_windows.cpp)
elseif(APPLE)
  set(PX_PLATFORM src/platform_posix.cpp)
else()
  set(PX_PLATFORM src/platform_posix.cpp)
endif()

add_executable(shellm src/main.cpp src/filter.cpp src/render.cpp src/latex.cpp src/config.cpp ${PX_PLATFORM})

target_compile_definitions(shellm PRIVATE PX_VERSION="${PROJECT_VERSION}")
target_link_libraries(shellm PRIVATE md4c)

if(MSVC)
  # /utf-8: the sources contain box-drawing characters and bullets
  target_compile_options(shellm PRIVATE /W4 /utf-8 /permissive-)
else()
  target_compile_options(shellm PRIVATE -Wall -Wextra)
endif()

if(WIN32)
  target_compile_definitions(shellm PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
elseif(NOT APPLE)
  target_link_libraries(shellm PRIVATE util)  # forkpty
endif()

# Dynamic platform and architecture output directory
if(WIN32)
  set(SHELLM_PLATFORM "win")
elseif(APPLE)
  set(SHELLM_PLATFORM "macos")
else()
  set(SHELLM_PLATFORM "linux")
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(SHELLM_ARCH "x64")
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
  set(SHELLM_ARCH "x86")
else()
  set(SHELLM_ARCH "unknown")
endif()

set_target_properties(shellm PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>/${SHELLM_PLATFORM} ${SHELLM_ARCH}"
)

install(TARGETS shellm RUNTIME DESTINATION bin)
