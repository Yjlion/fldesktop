# fl-torbrowser: installs Tor Browser from the Tor Project for the user and
# starts it (optional: its own package, not installed by default)
add_library(fl-torbrowser-util STATIC tor_util.cpp)
target_include_directories(fl-torbrowser-util PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(fl-torbrowser-util PUBLIC fld)
add_executable(fl-torbrowser main.cpp)
target_link_libraries(fl-torbrowser PRIVATE fl-torbrowser-util fld)
target_compile_definitions(fl-torbrowser PRIVATE
  FLD_TORBROWSER_KEYRING="${CMAKE_INSTALL_FULL_DATADIR}/fldesktop/torbrowser-keyring.gpg")
install(TARGETS fl-torbrowser RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# the Tor Browser Developers' signing key (fingerprint in tor_util.cpp)
install(FILES ${CMAKE_SOURCE_DIR}/data/torbrowser/torbrowser-keyring.gpg DESTINATION ${CMAKE_INSTALL_DATADIR}/fldesktop)
