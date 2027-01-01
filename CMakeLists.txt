cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" OFF)
option(ENABLE_QT "Use Qt functionality" OFF)

include(compilerconfig)
include(defaults)
include(helpers)

add_library(${CMAKE_PROJECT_NAME} MODULE)

find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

if(ENABLE_FRONTEND_API)
  find_package(obs-frontend-api REQUIRED)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)
endif()

if(ENABLE_QT)
  find_package(Qt6 COMPONENTS Widgets Core Network)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets Qt6::Network)
  target_compile_options(
    ${CMAKE_PROJECT_NAME}
    PRIVATE $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-quoted-include-in-framework-header -Wno-comma>
  )
  set_target_properties(
    ${CMAKE_PROJECT_NAME}
    PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
  )
endif()

target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE
    src/bible.cpp
    src/bible.hpp
    src/browser-event.hpp
    src/nera-dock.cpp
    src/nera-dock.hpp
    src/nera-common.hpp
    src/nera-backup.cpp
    src/remote-server.cpp
    src/qr-code.cpp
    src/nera-extras.cpp
    src/nera-extras.hpp
    src/nera-services.cpp
    src/nera-services.hpp
    src/nera-voice.cpp
    src/nera-voice.hpp
    src/nera-voice-parse.cpp
    src/nera-voice-parse.hpp
    src/nera-songs.cpp
    src/nera-songs.hpp
    src/lt-canvas.cpp
    src/lt-canvas.hpp
    src/lt-editor.cpp
    src/lt-editor.hpp
    src/plugin-main.cpp src/projection-mode.cpp src/projection-mode.hpp src/stage-scene.cpp src/stage-scene.hpp
)

# Voice recognition (whisper.cpp, built into the plugin). Turn it off with -DNERA_VOICE=OFF.
option(NERA_VOICE "Suggest the Bible references said aloud (whisper.cpp), put aside for now" OFF)
if(NERA_VOICE)
  include(FetchContent)
  set(_nera_werror ${CMAKE_COMPILE_WARNING_AS_ERROR})
  set(CMAKE_COMPILE_WARNING_AS_ERROR OFF)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
  set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
  set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
  # The graphics card (Metal) is left out for now: Accelerate already speeds up the processor on Macs.
  set(GGML_METAL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    whisper
    GIT_REPOSITORY https://github.com/ggml-org/whisper.cpp.git
    GIT_TAG v1.9.6
    GIT_SHALLOW ON
    EXCLUDE_FROM_ALL # its own install rules must not end up in the plugin package
  )
  FetchContent_MakeAvailable(whisper)
  set(CMAKE_COMPILE_WARNING_AS_ERROR ${_nera_werror})
  # The warnings of the project (-Werror) must not apply to the code of whisper.cpp.
  foreach(_nera_lib whisper ggml ggml-base ggml-cpu ggml-blas ggml-metal)
    if(TARGET ${_nera_lib})
      if(MSVC)
        target_compile_options(${_nera_lib} PRIVATE /W0 /WX-)
      else()
        target_compile_options(${_nera_lib} PRIVATE -w -Wno-error)
      endif()
      set_target_properties(
        ${_nera_lib}
        PROPERTIES XCODE_ATTRIBUTE_GCC_TREAT_WARNINGS_AS_ERRORS NO XCODE_ATTRIBUTE_GCC_WARN_INHIBIT_ALL_WARNINGS YES
      )
    endif()
  endforeach()
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE whisper)
  target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE NERA_VOICE=1)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Keep the symbols of ggml to ourselves: other plugins may carry their own copy.
    target_link_options(${CMAKE_PROJECT_NAME} PRIVATE -Wl,--exclude-libs,ALL)
  endif()
endif()

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})
