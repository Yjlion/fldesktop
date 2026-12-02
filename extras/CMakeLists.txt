# The optional browsers, built from upstream sources: fl-dillo (Dillo,
# patched, with FLTK 1.4) and fl-netsurf (NetSurf's engine with fldesktop's
# FLTK front end). Not part of the default build; tools/fetch-extras.sh
# downloads the sources named in extras/sources.txt into third_party/.
include(ExternalProject)

set(FLD_EXTRAS_DIR "${CMAKE_SOURCE_DIR}/third_party" CACHE PATH
    "Where tools/fetch-extras.sh put the upstream source archives")

# name, file and sha256 from sources.txt
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/sources.txt _sources REGEX "^[a-z]")
foreach(line ${_sources})
  string(REGEX REPLACE "[ \t]+" ";" f "${line}")
  list(GET f 0 _name)
  list(GET f 1 _file)
  list(GET f 3 _sha)
  set(FLD_SRC_${_name}_FILE "${FLD_EXTRAS_DIR}/${_file}")
  set(FLD_SRC_${_name}_SHA256 "${_sha}")
endforeach()

macro(fld_require_source name)
  if(NOT EXISTS "${FLD_SRC_${name}_FILE}")
    message(FATAL_ERROR "${FLD_SRC_${name}_FILE} is missing: run tools/fetch-extras.sh first")
  endif()
endmacro()

if(NOT FLTK_CONFIG)
  find_program(FLTK_CONFIG fltk-config REQUIRED)
endif()
set(_jobs "")
include(ProcessorCount)
ProcessorCount(_n)
if(_n GREATER 0)
  set(_jobs -j${_n})
endif()

# ---- Dillo ------------------------------------------------------------------
if(FLD_BUILD_DILLO)
  fld_require_source(dillo)
  file(GLOB _dillo_patches ${CMAKE_CURRENT_SOURCE_DIR}/dillo/patches/*.patch)
  list(SORT _dillo_patches)
  set(_patch_cmds)
  foreach(p ${_dillo_patches})
    list(APPEND _patch_cmds COMMAND patch -p1 -N -i ${p})
  endforeach()
  ExternalProject_Add(dillo-upstream
    URL ${FLD_SRC_dillo_FILE}
    URL_HASH SHA256=${FLD_SRC_dillo_SHA256}
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    PATCH_COMMAND ${CMAKE_COMMAND} -E true ${_patch_cmds}
    CONFIGURE_COMMAND <SOURCE_DIR>/configure
      --prefix=${CMAKE_INSTALL_PREFIX}
      --sysconfdir=${CMAKE_INSTALL_FULL_SYSCONFDIR}
      --libdir=${CMAKE_INSTALL_FULL_LIBDIR}
      --enable-experimental-fltk --enable-ipv6 --enable-tls --enable-cookies
      FLTK_CONFIG=${FLTK_CONFIG}
    BUILD_COMMAND make ${_jobs}
    BUILD_IN_SOURCE ON
    INSTALL_COMMAND "")
  ExternalProject_Get_Property(dillo-upstream SOURCE_DIR)
  # Dillo's own install, into the same staging directory (DESTDIR)
  install(CODE "execute_process(COMMAND make install \"DESTDIR=\$ENV{DESTDIR}\"
                                WORKING_DIRECTORY \"${SOURCE_DIR}\" RESULT_VARIABLE r)
                if(r)
                  message(FATAL_ERROR \"installing Dillo failed\")
                endif()
                # fl-dillo.desktop starts it in the desktop's look instead
                file(REMOVE \"\$ENV{DESTDIR}${CMAKE_INSTALL_FULL_DATADIR}/applications/dillo.desktop\")")

  add_executable(fl-dillo dillo/fl_dillo.cpp)
  target_link_libraries(fl-dillo PRIVATE fld)
  target_compile_definitions(fl-dillo PRIVATE FLD_DILLO_BIN="${CMAKE_INSTALL_FULL_BINDIR}/dillo")
  add_dependencies(fl-dillo dillo-upstream)
  install(TARGETS fl-dillo RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES dillo/fl-dillo.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES dillo/fl-dillo.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
  install(FILES dillo/fl-dillo.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
endif()

# ---- NetSurf ----------------------------------------------------------------
if(FLD_BUILD_NETSURF)
  fld_require_source(netsurf)
  file(GLOB _ns_frontend ${CMAKE_CURRENT_SOURCE_DIR}/netsurf/fltk/*)
  file(GLOB _ns_patches ${CMAKE_CURRENT_SOURCE_DIR}/netsurf/patches/*.patch)
  list(SORT _ns_patches)
  set(_ns_patch_cmds)
  foreach(p ${_ns_patches})
    list(APPEND _ns_patch_cmds COMMAND patch -p1 -N -i ${p})
  endforeach()
  # the bundled libraries go into a shared library: position-independent code
  set(_ns_env ${CMAKE_COMMAND} -E env "CFLAGS=-fPIC -O2" "FLTK_CONFIG=${FLTK_CONFIG}")
  ExternalProject_Add(netsurf-upstream
    URL ${FLD_SRC_netsurf_FILE}
    URL_HASH SHA256=${FLD_SRC_netsurf_SHA256}
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    PATCH_COMMAND ${CMAKE_COMMAND} -E true ${_ns_patch_cmds}
    CONFIGURE_COMMAND ""
    # the libraries once (netsurf-all's build-stamp), then NetSurf with the
    # FLTK front end; again whenever extras/netsurf/fltk changes
    BUILD_COMMAND ${_ns_env} make ${_jobs} TARGET=fltk PREFIX=${CMAKE_INSTALL_PREFIX} build
          COMMAND ${_ns_env} "PKG_CONFIG_PATH=<SOURCE_DIR>/inst-fltk/lib/pkgconfig"
                  make ${_jobs} -C netsurf TARGET=fltk PREFIX=${CMAKE_INSTALL_PREFIX}
    BUILD_IN_SOURCE ON
    BUILD_ALWAYS ON
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS <SOURCE_DIR>/netsurf/libnsfl.so)
  ExternalProject_Get_Property(netsurf-upstream SOURCE_DIR)
  set(_ns ${SOURCE_DIR})
  # the front end goes into NetSurf's tree as frontends/fltk; its resources
  # are the GTK front end's (CSS, Messages, welcome pages)
  ExternalProject_Add_Step(netsurf-upstream frontend
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/netsurf/fltk ${_ns}/netsurf/frontends/fltk
    COMMAND ${CMAKE_COMMAND} -E create_symlink ../gtk/res ${_ns}/netsurf/frontends/fltk/res
    DEPENDEES patch
    DEPENDERS build
    DEPENDS ${_ns_frontend})

  add_library(nsfl SHARED IMPORTED GLOBAL)
  set_target_properties(nsfl PROPERTIES IMPORTED_LOCATION ${_ns}/netsurf/libnsfl.so IMPORTED_NO_SONAME OFF)
  add_dependencies(nsfl netsurf-upstream)

  set(FLD_NETSURF_RES ${CMAKE_INSTALL_FULL_DATADIR}/fldesktop-netsurf)
  set(FLD_NETSURF_LIBDIR ${CMAKE_INSTALL_FULL_LIBDIR}/fldesktop)
  add_executable(fl-netsurf netsurf/app/main.cpp)
  target_include_directories(fl-netsurf PRIVATE netsurf/fltk)
  target_link_libraries(fl-netsurf PRIVATE fld nsfl)
  target_compile_definitions(fl-netsurf PRIVATE FLD_NETSURF_RESOURCES="${FLD_NETSURF_RES}")
  add_dependencies(fl-netsurf netsurf-upstream)
  set_target_properties(fl-netsurf PROPERTIES INSTALL_RPATH ${FLD_NETSURF_LIBDIR})
  install(TARGETS fl-netsurf RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES ${_ns}/netsurf/libnsfl.so DESTINATION ${CMAKE_INSTALL_LIBDIR}/fldesktop)
  # NetSurf's resources, with the links in its tree followed
  set(_res ${_ns}/netsurf/frontends/gtk/res)
  install(CODE "
    set(d \"\$ENV{DESTDIR}${FLD_NETSURF_RES}\")
    file(MAKE_DIRECTORY \"\${d}\")
    foreach(f languages SearchEngines ca-bundle.txt default.css adblock.css quirks.css internal.css
              credits.html licence.html welcome.html Messages default.ico favicon.png netsurf.png
              icons throbber de en fr it ja nl zh_CN)
      if(EXISTS \"${_res}/\${f}\")
        execute_process(COMMAND cp -rL \"${_res}/\${f}\" \"\${d}/\")
      endif()
    endforeach()")
  install(FILES netsurf/fl-netsurf.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES netsurf/fl-netsurf.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
  install(FILES netsurf/fl-netsurf.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
  # running from the build tree: FLD_NETSURF_RESOURCES=<build>/... fl-netsurf
  message(STATUS "fl-netsurf: run uninstalled with FLD_NETSURF_RESOURCES=${_res}")
endif()
