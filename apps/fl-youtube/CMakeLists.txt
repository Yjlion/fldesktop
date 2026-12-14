# fl-youtube: a YouTube viewer that plays in fl-media-player and uses its
# yt-dlp and QuickJS-ng (optional: its own package, not installed by default)
add_library(fl-youtube-util STATIC yt_util.cpp proc.cpp)
target_include_directories(fl-youtube-util PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(fl-youtube-util PUBLIC fld)
add_executable(fl-youtube main.cpp grid_view.cpp)
find_package(Threads REQUIRED)
target_link_libraries(fl-youtube PRIVATE fl-youtube-util fl-media-helpers fld Threads::Threads)
install(TARGETS fl-youtube RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
