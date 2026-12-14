# ----------------------------------------------------------------------------
# utils/CMakeLists.txt
# ----------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.24)

set(PROJECT_UTILS_DIR ${PROJECT_BASE_DIR}/utils)

add_compile_options(-Wall -O1 -Wno-variadic-macros -ggdb)

add_library(utilities STATIC
        ${PROJECT_UTILS_DIR}/utilities.cpp
        ${PROJECT_UTILS_DIR}/md5.cpp
)
target_link_libraries(utilities nlohmann_json::nlohmann_json)

add_library(logentry STATIC
        ${PROJECT_UTILS_DIR}/logentry.cpp
)
target_link_libraries(logentry nlohmann_json::nlohmann_json $<IF:$<PLATFORM_ID:Darwin>,,stdc++fs>)

add_library(network STATIC
        ${PROJECT_UTILS_DIR}/network.cpp
)
target_link_libraries(network nlohmann_json::nlohmann_json)

if(ENABLE_SHM_OUTPUT)
  # Upstream installs its config directly in <prefix>/lib/cmake, which find_package does not search
  find_package(ImageStreamIO CONFIG REQUIRED PATHS /usr/local/lib/cmake)

  add_library(shared_memory_writer STATIC
          ${PROJECT_UTILS_DIR}/shared_memory_writer.cpp
  )
  target_include_directories(shared_memory_writer PRIVATE ${PROJECT_BASE_DIR}/common ${PROJECT_BASE_DIR}/utils)
  target_link_libraries(shared_memory_writer nlohmann_json::nlohmann_json ImageStreamIO::ImageStreamIO)

  if(CAMERAD_BUILD_TOOLS)
    add_executable(shm_reader
            ${PROJECT_UTILS_DIR}/shm_reader.cpp
    )
    target_link_libraries(shm_reader ImageStreamIO::ImageStreamIO)
    set_target_properties(shm_reader PROPERTIES OUTPUT_NAME camerad-shm-reader)
  endif()
endif()

if(ENABLE_ZMQ_OUTPUT)
  find_package(cppzmq REQUIRED)

  add_library(zmq_writer STATIC
          ${PROJECT_UTILS_DIR}/zmq_writer.cpp
  )
  target_include_directories(zmq_writer PRIVATE ${PROJECT_BASE_DIR}/common ${PROJECT_BASE_DIR}/utils)
  target_link_libraries(zmq_writer nlohmann_json::nlohmann_json cppzmq)
endif()

add_library(fits_writer STATIC
        ${PROJECT_UTILS_DIR}/fits_writer.cpp
)
target_include_directories(fits_writer PRIVATE ${PROJECT_BASE_DIR}/common ${PROJECT_BASE_DIR}/utils)
find_library(FITSWRITER_CCFITS_LIB CCfits NAMES libCCfits PATHS /usr/local/lib /opt/homebrew/lib)
find_library(FITSWRITER_CFITS_LIB cfitsio NAMES libcfitsio PATHS /usr/local/lib /opt/homebrew/lib)
target_link_libraries(fits_writer
        nlohmann_json::nlohmann_json
        utilities
        ${FITSWRITER_CCFITS_LIB}
        ${FITSWRITER_CFITS_LIB}
)

add_library(frame_output_factory STATIC
        ${PROJECT_UTILS_DIR}/frame_output_factory.cpp
)
target_include_directories(frame_output_factory PRIVATE ${PROJECT_BASE_DIR}/common ${PROJECT_BASE_DIR}/utils)
target_link_libraries(frame_output_factory
        nlohmann_json::nlohmann_json
        fits_writer
)
if(ENABLE_SHM_OUTPUT)
  target_link_libraries(frame_output_factory shared_memory_writer)
  target_compile_definitions(frame_output_factory PRIVATE CAMERAD_HAVE_SHM)
endif()
if(ENABLE_ZMQ_OUTPUT)
  target_link_libraries(frame_output_factory zmq_writer)
  target_compile_definitions(frame_output_factory PRIVATE CAMERAD_HAVE_ZMQ)
endif()

if(CAMERAD_BUILD_TOOLS)
  add_executable(listener
          ${PROJECT_UTILS_DIR}/listener.cpp
  )

  add_executable(socksend
          ${PROJECT_UTILS_DIR}/sendcmd.cpp
  )

  # Prefixed because these names are too generic for a shared bin directory
  set_target_properties(socksend PROPERTIES OUTPUT_NAME camerad-socksend)
endif()

if(CAMERAD_BUILD_TOOLS AND CAMERAD_INSTALL)
  install(TARGETS socksend RUNTIME DESTINATION ${CAMERAD_INSTALL_BINDIR})
  if (ENABLE_SHM_OUTPUT)
    install(TARGETS shm_reader RUNTIME DESTINATION ${CAMERAD_INSTALL_BINDIR})
  endif()
endif()
