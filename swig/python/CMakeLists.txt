# Match the extension headers to the interpreter used for native builds.
if(CMAKE_CROSSCOMPILING)
    find_package(Python3 REQUIRED COMPONENTS Development.Module)
else()
    if(NOT DEFINED Python3_EXECUTABLE AND NOT Python3_FIND_VIRTUALENV STREQUAL "STANDARD"
       AND IS_ABSOLUTE "$ENV{VIRTUAL_ENV}" AND EXISTS "$ENV{VIRTUAL_ENV}/bin/python3")
        set(Python3_EXECUTABLE "$ENV{VIRTUAL_ENV}/bin/python3")
    endif()
    find_package(Python3 REQUIRED COMPONENTS Interpreter Development.Module)
endif()

# Include headers
set(SWIG_OUTFILE_DIR ${CMAKE_CURRENT_BINARY_DIR}/_pyswig)

# CMake's SWIG scanner does not reliably follow the nested %include chain in
# python.i -> xcomm.i.  Track public headers recursively, including component
# subdirectories, so incremental builds cannot leave a stale Python wrapper.
file(GLOB_RECURSE XSPCOMM_SWIG_HEADERS CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/../../include/xspcomm/*.h")
set_property(SOURCE python.i PROPERTY DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/../xcomm.i;${CMAKE_CURRENT_SOURCE_DIR}/../view_raw.i;${XSPCOMM_SWIG_HEADERS}")
# UseSWIG consumes this variable when it creates the SWIG custom command.
# The source DEPENDS property alone is not propagated by every CMake generator
# (notably Unix Makefiles when xcomm is a Picker subdirectory).
set(SWIG_MODULE_pyxspcomm_EXTRA_DEPS
        "${CMAKE_CURRENT_SOURCE_DIR}/../xcomm.i;${CMAKE_CURRENT_SOURCE_DIR}/../view_raw.i;${XSPCOMM_SWIG_HEADERS}")

# Add swig module
string(TOLOWER "$ENV{BUILD_XSPCOMM_VCS_UVMPS}" swig_vcs_pubsub)
if (NOT "${swig_vcs_pubsub}" STREQUAL "")
    set(VCS_HOME "$ENV{VCS_HOME}")
    set(UVMC_HOME "$ENV{UVMC_HOME}")
    set_property(SOURCE python_uvmps.i PROPERTY CPLUSPLUS ON)
    set_property(SOURCE python_uvmps.i PROPERTY DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/../xcomm.i;${XSPCOMM_SWIG_HEADERS}")
    swig_add_library(pyxspcomm LANGUAGE python SOURCES
            python_uvmps.i
            thirdcall.cpp
    )
    add_dependencies(pyxspcomm uvmps_vcs)
    target_link_options(pyxspcomm PRIVATE
            -L./
            -L/lib64
    )
    target_link_libraries(pyxspcomm PRIVATE xspcomm
            ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/libuvmps_vcs.so
    )
else ()
    set_property(SOURCE python.i PROPERTY CPLUSPLUS ON)
    swig_add_library(pyxspcomm LANGUAGE python SOURCES
            python.i
            thirdcall.cpp
    )
    target_link_libraries(pyxspcomm PRIVATE xspcomm Python3::Module)
endif ()

target_include_directories(pyxspcomm PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# set buld output directory
set(XCOMM_LIB_DIR ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/../python/xspcomm)
if(BUILD_TESTING)
    if(CMAKE_CROSSCOMPILING)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
    endif()
    configure_file(${PROJECT_SOURCE_DIR}/tests/bindings/python/test_xdata_value.py
        ${CMAKE_CURRENT_BINARY_DIR}/test_xdata_value.py COPYONLY)
    add_test(NAME test_xdata_value_python
        COMMAND ${CMAKE_COMMAND} -E env "PYTHONPATH=${XCOMM_LIB_DIR}/.."
            ${Python3_EXECUTABLE} ${CMAKE_CURRENT_BINARY_DIR}/test_xdata_value.py -v)
    configure_file(${PROJECT_SOURCE_DIR}/tests/bindings/python/test_xarray.py
        ${CMAKE_CURRENT_BINARY_DIR}/test_xarray.py COPYONLY)
    add_test(NAME test_xarray_python
        COMMAND ${CMAKE_COMMAND} -E env "PYTHONPATH=${XCOMM_LIB_DIR}/.."
            ${Python3_EXECUTABLE} ${CMAKE_CURRENT_BINARY_DIR}/test_xarray.py -v)
    configure_file(${PROJECT_SOURCE_DIR}/tests/bindings/python/test_xstruct.py
        ${CMAKE_CURRENT_BINARY_DIR}/test_xstruct.py COPYONLY)
    add_test(NAME test_xstruct_python
        COMMAND ${CMAKE_COMMAND} -E env "PYTHONPATH=${XCOMM_LIB_DIR}/.."
            ${Python3_EXECUTABLE} ${CMAKE_CURRENT_BINARY_DIR}/test_xstruct.py -v)
endif()
set(STAGE_NATIVE_LIBRARY_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/../StageSharedLibrary.cmake)
# set rpath prefix
set(RPATH_PREFIX "")
if (CMAKE_SYSTEM_NAME MATCHES "Darwin")
    # macOS doesn't support $ORIGIN
    set(RPATH_PREFIX "@loader_path")
elseif (CMAKE_SYSTEM_NAME MATCHES "Linux")
    set(RPATH_PREFIX "$ORIGIN")
endif ()
# set rpath
if (SKBUILD OR NOT "$ENV{XSPCOMM_BUILD_WHEEL}" STREQUAL "")
    # The wheel carries libxspcomm beside the SWIG extension. No build-host
    # or user-specific search paths may leak into a distributable binary.
    set(PYXSPCOMM_RPATH "${RPATH_PREFIX}/")
else ()
    set(PYXSPCOMM_RPATH
            "${RPATH_PREFIX}/"
            "${RPATH_PREFIX}/../../lib"
            "${RPATH_PREFIX}/../picker/share/picker/lib"
            "${RPATH_PREFIX}/../picker/lib"
            "$ENV{HOME}/.local/lib"
            "/usr/local/lib"
    )
endif ()

set_target_properties(pyxspcomm
        PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY ${SWIG_OUTFILE_DIR}
        INSTALL_RPATH "${PYXSPCOMM_RPATH}"
        BUILD_WITH_INSTALL_RPATH true
)

# copy file
set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/pyxspcomm.py PROPERTIES GENERATED TRUE)
add_custom_command(
        OUTPUT ${XCOMM_LIB_DIR}/info.py
        COMMAND ${CMAKE_COMMAND}
            "-DDEST_DIR=${XCOMM_LIB_DIR}"
            "-DTARGET_FILE=$<TARGET_FILE:pyxspcomm>"
            "-DTARGET_FILE_NAME=$<TARGET_FILE_NAME:pyxspcomm>"
            "-DTARGET_LINKER_FILE_NAME=$<TARGET_LINKER_FILE_NAME:pyxspcomm>"
            "-DPLATFORM_NAME=${CMAKE_SYSTEM_NAME}"
            "-DPROJECT_VERSION=${PROJECT_VERSION}"
            -P ${STAGE_NATIVE_LIBRARY_SCRIPT}
        COMMAND ${CMAKE_COMMAND}
            "-DDEST_DIR=${XCOMM_LIB_DIR}"
            "-DTARGET_FILE=$<TARGET_FILE:xspcomm>"
            "-DTARGET_FILE_NAME=$<TARGET_FILE_NAME:xspcomm>"
            "-DTARGET_LINKER_FILE_NAME=$<TARGET_LINKER_FILE_NAME:xspcomm>"
            "-DTARGET_SONAME_FILE_NAME=$<TARGET_SONAME_FILE_NAME:xspcomm>"
            "-DPLATFORM_NAME=${CMAKE_SYSTEM_NAME}"
            "-DPROJECT_VERSION=${PROJECT_VERSION}"
            -P ${STAGE_NATIVE_LIBRARY_SCRIPT}
        COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_BINARY_DIR}/pyxspcomm.py
            ${XCOMM_LIB_DIR}/pyxspcomm.py
        COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_SOURCE_DIR}/xcomm.py
            ${XCOMM_LIB_DIR}/__init__.py
        COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_SOURCE_DIR}/info.py
            ${XCOMM_LIB_DIR}/info.py
        DEPENDS
            pyxspcomm
            ${STAGE_NATIVE_LIBRARY_SCRIPT}
            ${CMAKE_CURRENT_SOURCE_DIR}/xcomm.py
            ${CMAKE_CURRENT_SOURCE_DIR}/info.py
)

add_custom_target(
        _DummyTarget_stage_pyxspcomm ALL
        DEPENDS ${XCOMM_LIB_DIR}/info.py
)

install(DIRECTORY ${XCOMM_LIB_DIR} DESTINATION ${XSPCOMM_INSTALL_PREFIX}share/picker/python USE_SOURCE_PERMISSIONS)

if (SKBUILD OR NOT "$ENV{XSPCOMM_BUILD_WHEEL}" STREQUAL "")
    install(DIRECTORY ${XCOMM_LIB_DIR} DESTINATION "." USE_SOURCE_PERMISSIONS)
endif ()
