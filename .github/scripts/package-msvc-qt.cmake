cmake_minimum_required(VERSION 3.22)
find_package(Git REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
if(NOT IS_ABSOLUTE "${DOWNLOADS}" OR NOT IS_ABSOLUTE "${OUTPUT}")
    message(FATAL_ERROR "Supply absolute DOWNLOADS and OUTPUT paths")
endif()

set(root "${CMAKE_CURRENT_LIST_DIR}/../..")
set(repo "${DOWNLOADS}/qt-release.git")
file(MAKE_DIRECTORY "${DOWNLOADS}")
execute_process(COMMAND "${GIT_EXECUTABLE}" init --bare "${repo}" COMMAND_ERROR_IS_FATAL ANY)

function(fetch_qt_module module commit)
    # Use the same filename, tree layout and line endings as vcpkg_from_git.
    set(name "purity-qt6-${commit}.tar.gz")
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${repo}" fetch --depth 1 --no-tags
        "https://github.com/qt/${module}.git" refs/tags/v6.8.4-lts-lgpl COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${repo}" rev-parse "FETCH_HEAD^{commit}"
        OUTPUT_VARIABLE actual OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    if(NOT actual STREQUAL commit)
        message(FATAL_ERROR "Unexpected ${module} revision ${actual}, expected ${commit}")
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${repo}" -c core.autocrlf=false archive
        "${commit}" -o "${DOWNLOADS}/${name}" COMMAND_ERROR_IS_FATAL ANY)
    set(archives ${archives} "${name}" PARENT_SCOPE)
endfunction()

include("${root}/depends/vcpkg-ports/purity-qt6/qt-sources.cmake")
execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${root}" log -1 --format=%at
    OUTPUT_VARIABLE epoch OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${root}/contrib/guix/libexec/write-qt-source-tar.py"
    "${OUTPUT}" "${epoch}" ${archives} WORKING_DIRECTORY "${DOWNLOADS}" COMMAND_ERROR_IS_FATAL ANY)
