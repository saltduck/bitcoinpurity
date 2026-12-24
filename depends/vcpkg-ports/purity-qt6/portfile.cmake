function(fetch_qt_module module commit)
    vcpkg_from_git(
        OUT_SOURCE_PATH source
        URL "https://github.com/qt/${module}.git"
        REF "${commit}"
        FETCH_REF refs/tags/v6.8.4-lts-lgpl
        PATCHES ${ARGN}
    )
    set("${module}_source" "${source}" PARENT_SCOPE)
endfunction()

include("${CMAKE_CURRENT_LIST_DIR}/qt-sources.cmake")

set(qt_source "${CURRENT_BUILDTREES_DIR}/qt-6.8.4")
file(REMOVE_RECURSE "${qt_source}")
file(MAKE_DIRECTORY "${qt_source}/cmake")
file(COPY "${qt5_source}/CMakeLists.txt" DESTINATION "${qt_source}")
file(COPY "${qt5_source}/cmake/ECMOptionalAddSubdirectory.cmake"
          "${qt5_source}/cmake/QtTopLevelHelpers.cmake"
     DESTINATION "${qt_source}/cmake")
foreach(module IN ITEMS qtbase qttools qttranslations)
    file(COPY "${${module}_source}/" DESTINATION "${qt_source}/${module}")
endforeach()

set(static_runtime OFF)
if(VCPKG_CRT_LINKAGE STREQUAL "static")
    set(static_runtime ON)
endif()
vcpkg_cmake_configure(
    SOURCE_PATH "${qt_source}"
    OPTIONS
        -DQT_NO_FORCE_SET_CMAKE_BUILD_TYPE=ON
        -DQT_USE_DEFAULT_CMAKE_OPTIMIZATION_FLAGS=ON
        -DQT_BUILD_EXAMPLES=OFF
        -DQT_BUILD_TESTS=OFF
        -DQT_GENERATE_SBOM=OFF
        -DFEATURE_openssl=OFF
        -DFEATURE_schannel=ON
        -DFEATURE_ssl=ON
        -DFEATURE_http=ON
        -DFEATURE_networkproxy=ON
        -DFEATURE_socks5=ON
        -DFEATURE_brotli=OFF
        -DFEATURE_relocatable=ON
        -DFEATURE_assistant=OFF
        -DFEATURE_designer=OFF
        -DFEATURE_qdoc=OFF
        -DFEATURE_clangcpp=OFF
        -DFEATURE_qmake=OFF
        -DFEATURE_static_runtime=${static_runtime}
        -DINSTALL_MKSPECSDIR=share/Qt6/mkspecs
    OPTIONS_DEBUG
        -DFEATURE_debug=ON
)
vcpkg_cmake_install(ADD_BIN_TO_PATH)

file(GLOB packages LIST_DIRECTORIES true "${CURRENT_PACKAGES_DIR}/share/Qt6*")
foreach(package IN LISTS packages)
    get_filename_component(name "${package}" NAME)
    if(IS_DIRECTORY "${package}" AND NOT name STREQUAL "Qt6")
        vcpkg_cmake_config_fixup(PACKAGE_NAME "${name}" CONFIG_PATH "share/${name}" TOOLS_PATH "tools/${PORT}")
    endif()
endforeach()

file(GLOB_RECURSE debug_targets "${CURRENT_PACKAGES_DIR}/share/*Targets-debug.cmake")
foreach(target IN LISTS debug_targets)
    vcpkg_replace_string("${target}" [[${_IMPORT_PREFIX}/plugins/]] [[${_IMPORT_PREFIX}/debug/plugins/]] IGNORE_UNCHANGED)
endforeach()

set(tools_dir "${CURRENT_PACKAGES_DIR}/tools/${PORT}")
file(GLOB executables "${CURRENT_PACKAGES_DIR}/bin/*.exe")
foreach(executable IN LISTS executables)
    get_filename_component(name "${executable}" NAME_WE)
    list(APPEND tools "${name}")
endforeach()
vcpkg_copy_tools(TOOL_NAMES ${tools} DESTINATION "${tools_dir}" AUTO_CLEAN)
file(GLOB dlls "${CURRENT_PACKAGES_DIR}/bin/*.dll")
if(dlls)
    file(COPY ${dlls} DESTINATION "${tools_dir}")
endif()

file(GLOB debug_executables "${CURRENT_PACKAGES_DIR}/debug/bin/*.exe")
if(debug_executables)
    file(REMOVE ${debug_executables})
endif()
file(GLOB build_wrappers "${CURRENT_PACKAGES_DIR}/bin/*.bat" "${CURRENT_PACKAGES_DIR}/debug/bin/*.bat")
if(build_wrappers)
    file(REMOVE ${build_wrappers})
endif()
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")
vcpkg_copy_pdbs()
vcpkg_fixup_pkgconfig()

foreach(module IN ITEMS qtbase qttools qttranslations)
    file(INSTALL "${${module}_source}/LICENSES/" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}/licenses/${module}")
endforeach()
vcpkg_install_copyright(FILE_LIST "${qtbase_source}/LICENSES/LGPL-3.0-only.txt")
