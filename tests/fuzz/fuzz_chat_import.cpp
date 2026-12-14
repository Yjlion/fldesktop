// Text fl-ai-chat reads from outside: SillyTavern chat logs (.jsonl) and
// the Markdown of replies (in role-play too), then written back out.
#include "markdown.h"
#include "prompt.h"
#include "transfer.h"
#include <cstdint>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  std::string s(reinterpret_cast<const char *>(data), size);
  for (bool rp : {false, true}) {
    auto blocks = aichat::md::parse(s, rp);
    for (auto &b : blocks) aichat::md::plain(b.runs);
  }
  aichat::clean_reply(s, "You", true);
  aichat::safe_file_name(s);
  aichat::Imported im;
  std::string err;
  if (aichat::import_st_jsonl(s, im, err)) {
    std::vector<std::pair<std::string, std::string>> copies;
    aichat::export_st_jsonl(im.chat, "You", im.card_name);
    aichat::export_markdown(im.chat, "You", im.card_name, "files", copies);
  }
  return 0;
}
