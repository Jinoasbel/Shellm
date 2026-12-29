cmake_minimum_required(VERSION 3.18)  # SOURCE_SUBDIR below needs 3.18
project(project_x VERSION 0.1.0 LANGUAGES C CXX)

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

if(WIN32)
  set(PX_PLATFORM src/platform_windows.cpp)
else()
  set(PX_PLATFORM src/platform_posix.cpp)
endif()

add_executable(project_x src/main.cpp src/filter.cpp src/render.cpp ${PX_PLATFORM})
target_compile_definitions(project_x PRIVATE PX_VERSION="${PROJECT_VERSION}")
target_link_libraries(project_x PRIVATE md4c)

if(MSVC)
  # /utf-8: the sources contain box-drawing characters and bullets
  target_compile_options(project_x PRIVATE /W4 /utf-8 /permissive-)
else()
  target_compile_options(project_x PRIVATE -Wall -Wextra)
endif()

if(WIN32)
  target_compile_definitions(project_x PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
elseif(NOT APPLE)
  target_link_libraries(project_x PRIVATE util)  # forkpty
endif()

install(TARGETS project_x RUNTIME DESTINATION bin)
