# fl-ai-chat: a client for AI chat, picture and sound services, with a
# character card mode for role-play (optional: its own package, not
# installed by default)
add_library(fl-ai-chat-util STATIC
  codec.cpp card.cpp prompt.cpp http.cpp backend.cpp store.cpp markdown.cpp transfer.cpp
  be_openai.cpp be_anthropic.cpp be_kobold.cpp be_a1111.cpp be_horde.cpp be_comfy.cpp)
target_include_directories(fl-ai-chat-util PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(fl-ai-chat-util PUBLIC fld)
find_package(Threads REQUIRED)
target_link_libraries(fl-ai-chat-util PUBLIC Threads::Threads)
# chat archives (.zip)
pkg_check_modules(AI_CHAT_ARCHIVE REQUIRED IMPORTED_TARGET libarchive)
target_link_libraries(fl-ai-chat-util PUBLIC PkgConfig::AI_CHAT_ARCHIVE)

add_executable(fl-ai-chat main.cpp lists.cpp jobs.cpp actions.cpp window.cpp chat_view.cpp dialogs.cpp keys.cpp)
target_link_libraries(fl-ai-chat PRIVATE fl-ai-chat-util fld)
if(TARGET fld-secret)
  target_link_libraries(fl-ai-chat PRIVATE fld-secret)
  target_compile_definitions(fl-ai-chat PRIVATE FLD_HAVE_SECRET=1)
endif()
install(TARGETS fl-ai-chat RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# default ComfyUI workflows (API format) with %placeholders%
install(DIRECTORY workflows/ DESTINATION ${CMAKE_INSTALL_DATADIR}/fldesktop/ai-chat/workflows)
