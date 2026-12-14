// fl-ai-chat: the Markdown that models write, read into blocks and styled
// runs of text for the chat view to lay out (no FLTK here: tested on its
// own). Paragraph lines keep their line breaks, as chat replies expect.
// In role-play, "speech" and *actions* get their own styles.
#pragma once
#include <string>
#include <vector>

namespace aichat {
namespace md {

enum Style : unsigned {
  Bold = 1,
  Italic = 2,
  Code = 4,
  Strike = 8,
  Link = 16,
  Speech = 32, // role-play: "what is said"
  Action = 64, // role-play: *what is done*
};

struct Run {
  std::string text;
  unsigned style = 0;
  std::string url; // links
  bool operator==(const Run &o) const { return text == o.text && style == o.style && url == o.url; }
};
using Runs = std::vector<Run>;

enum class Kind { Paragraph, Heading, Bullet, Numbered, Task, Quote, Code, Rule, Table, Blank };

struct Block {
  Kind kind = Kind::Paragraph;
  int level = 0;      // headings: 1-6; lists: how deep (0 at the margin); quotes: how many >
  std::string marker; // numbered lists: "1." as written
  bool checked = false;
  Runs runs;
  // code
  std::string lang;
  std::vector<std::string> lines;
  bool open = false; // the fence is not closed yet (while a reply is written)
  // tables: rows of cells, the first row is the header
  std::vector<std::vector<Runs>> rows;
  std::vector<char> align; // 'l', 'c' or 'r' for each column
};

Runs parse_inline(const std::string &s, bool roleplay = false);
std::vector<Block> parse(const std::string &text, bool roleplay = false);
// The text of runs without their marks
std::string plain(const Runs &r);

} // namespace md
} // namespace aichat
