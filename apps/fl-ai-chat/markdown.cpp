#include "markdown.h"

#include <algorithm>
#include <cctype>

namespace aichat {
namespace md {

namespace {

bool word_char(unsigned char c) { return std::isalnum(c) || c >= 0x80; }
bool space(char c) { return c == ' ' || c == '\t'; }

std::string trim(const std::string &s) {
  size_t a = 0, b = s.size();
  while (a < b && (space(s[a]) || s[a] == '\r')) a++;
  while (b > a && (space(s[b - 1]) || s[b - 1] == '\r')) b--;
  return s.substr(a, b - a);
}

bool starts(const std::string &s, size_t i, const char *p) {
  for (size_t k = 0; p[k]; k++)
    if (i + k >= s.size() || s[i + k] != p[k]) return false;
  return true;
}

// the end of a bare web address that starts at i
size_t url_end(const std::string &s, size_t i) {
  size_t e = i;
  while (e < s.size() && !std::isspace((unsigned char)s[e]) && s[e] != '<' && s[e] != '>' && s[e] != '"' &&
         s[e] != '`')
    e++;
  // punctuation after an address belongs to the sentence
  while (e > i) {
    char c = s[e - 1];
    if (c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?' || c == '\'' || c == '*' || c == '_')
      e--;
    else if (c == ')' && s.substr(i, e - i).find('(') == std::string::npos)
      e--;
    else
      break;
  }
  return e;
}

class InlineParser {
public:
  InlineParser(bool roleplay, unsigned base) : rp_(roleplay), st_(base) {}

  Runs run(const std::string &s) {
    size_t n = s.size();
    for (size_t i = 0; i < n;) {
      char c = s[i];
      unsigned char prev = i > 0 ? (unsigned char)s[i - 1] : ' ';
      if (c == '\\' && i + 1 < n && std::ispunct((unsigned char)s[i + 1])) {
        cur_ += s[i + 1];
        i += 2;
        continue;
      }
      if (c == '`') {
        size_t k = i;
        while (k < n && s[k] == '`') k++;
        std::string fence = s.substr(i, k - i);
        size_t e = s.find(fence, k);
        if (e == std::string::npos) { // not closed (yet): as written
          cur_ += fence;
          i = k;
          continue;
        }
        std::string code = s.substr(k, e - k);
        if (code.size() >= 2 && code.front() == ' ' && code.back() == ' ') code = code.substr(1, code.size() - 2);
        flush();
        push(code, st_ | Code, "");
        i = e + fence.size();
        continue;
      }
      if (c == '[') {
        size_t close = s.find("](", i + 1), nl = s.find('\n', i);
        if (close != std::string::npos && (nl == std::string::npos || close < nl)) {
          size_t end = s.find(')', close + 2);
          std::string url = end == std::string::npos ? "" : trim(s.substr(close + 2, end - close - 2));
          if (!url.empty() && (starts(url, 0, "http://") || starts(url, 0, "https://") || starts(url, 0, "mailto:"))) {
            flush();
            InlineParser inner(rp_, st_ | Link);
            for (auto &r : inner.run(s.substr(i + 1, close - i - 1))) push(r.text, r.style | Link, url);
            i = end + 1;
            continue;
          }
        }
      }
      if ((starts(s, i, "http://") || starts(s, i, "https://")) && !word_char(prev)) {
        size_t e = url_end(s, i);
        if (e > i + 8) {
          flush();
          std::string url = s.substr(i, e - i);
          push(url, st_ | Link, url);
          i = e;
          continue;
        }
      }
      if (starts(s, i, "~~")) {
        toggle(Strike);
        i += 2;
        continue;
      }
      if (c == '*' || c == '_') {
        size_t k = i;
        while (k < n && s[k] == c) k++;
        size_t count = k - i;
        unsigned char next = k < n ? (unsigned char)s[k] : ' ';
        bool can_open = !space(next) && next != '\n' && k < n;
        bool can_close = !space(prev) && i > 0;
        // _ only at the edges of words (snake_case stays as it is)
        if (c == '_') {
          can_open = can_open && !word_char(prev);
          can_close = can_close && !word_char(next);
        }
        unsigned italic = rp_ ? (Italic | Action) : Italic;
        unsigned want = count == 1 ? italic : count == 2 ? Bold : count == 3 ? (Bold | italic) : 0;
        if (want) {
          bool on = (st_ & want) == want;
          if ((on && can_close) || (!on && can_open)) {
            flush();
            if (on)
              st_ &= ~want;
            else
              st_ |= want;
            i = k;
            continue;
          }
        }
        cur_ += s.substr(i, count);
        i = k;
        continue;
      }
      if (rp_ && c == '"') {
        if (st_ & Speech) {
          cur_ += c;
          flush();
          st_ &= ~Speech;
        } else {
          flush();
          st_ |= Speech;
          cur_ += c;
        }
        i++;
        continue;
      }
      if (rp_ && starts(s, i, "\xe2\x80\x9c")) { // “
        flush();
        st_ |= Speech;
        cur_ += s.substr(i, 3);
        i += 3;
        continue;
      }
      if (rp_ && starts(s, i, "\xe2\x80\x9d")) { // ”
        cur_ += s.substr(i, 3);
        flush();
        st_ &= ~Speech;
        i += 3;
        continue;
      }
      cur_ += c;
      i++;
    }
    flush();
    return out_;
  }

private:
  bool rp_;
  unsigned st_;
  std::string cur_;
  Runs out_;

  void push(const std::string &text, unsigned style, const std::string &url) {
    if (text.empty()) return;
    if (!out_.empty() && out_.back().style == style && out_.back().url == url)
      out_.back().text += text;
    else
      out_.push_back({text, style, url});
  }
  void flush() {
    push(cur_, st_, "");
    cur_.clear();
  }
  void toggle(unsigned f) {
    flush();
    st_ ^= f;
  }
};

bool is_rule(const std::string &t) {
  if (t.size() < 3) return false;
  char c = t[0];
  if (c != '-' && c != '*' && c != '_') return false;
  int n = 0;
  for (char x : t) {
    if (x == c)
      n++;
    else if (!space(x))
      return false;
  }
  return n >= 3;
}

bool is_table_separator(const std::string &t) {
  if (t.find('-') == std::string::npos || t.find('|') == std::string::npos) return false;
  for (char c : t)
    if (c != '|' && c != '-' && c != ':' && !space(c)) return false;
  return true;
}

// a table row's cells (| at the ends is optional; \| and | in `code` are text)
std::vector<std::string> cells(const std::string &line) {
  std::string t = trim(line);
  if (!t.empty() && t[0] == '|') t = t.substr(1);
  if (!t.empty() && t.back() == '|' && (t.size() < 2 || t[t.size() - 2] != '\\')) t.pop_back();
  std::vector<std::string> out;
  std::string cur;
  bool code = false;
  for (size_t i = 0; i < t.size(); i++) {
    char c = t[i];
    if (c == '\\' && i + 1 < t.size() && t[i + 1] == '|') {
      cur += '|';
      i++;
      continue;
    }
    if (c == '`') code = !code;
    if (c == '|' && !code) {
      out.push_back(trim(cur));
      cur.clear();
      continue;
    }
    cur += c;
  }
  out.push_back(trim(cur));
  return out;
}

int indent_of(const std::string &line) {
  int n = 0;
  for (char c : line) {
    if (c == ' ')
      n++;
    else if (c == '\t')
      n += 4;
    else
      break;
  }
  return n;
}

} // namespace

Runs parse_inline(const std::string &s, bool roleplay) { return InlineParser(roleplay, 0).run(s); }

std::string plain(const Runs &r) {
  std::string s;
  for (auto &x : r) s += x.text;
  return s;
}

std::vector<Block> parse(const std::string &text, bool roleplay) {
  std::vector<Block> out;
  std::vector<std::string> lines;
  size_t at = 0;
  while (at <= text.size()) {
    size_t nl = text.find('\n', at);
    if (nl == std::string::npos) nl = text.size();
    std::string l = text.substr(at, nl - at);
    if (!l.empty() && l.back() == '\r') l.pop_back();
    lines.push_back(l);
    at = nl + 1;
  }
  Block *code = nullptr;
  std::string fence;
  for (size_t i = 0; i < lines.size(); i++) {
    const std::string &line = lines[i];
    std::string t = trim(line);
    if (code) {
      if (t.compare(0, fence.size(), fence) == 0 && trim(t.substr(fence.size())).empty()) {
        code->open = false;
        code = nullptr;
        continue;
      }
      std::string l = line;
      for (size_t k; (k = l.find('\t')) != std::string::npos;) l.replace(k, 1, "    ");
      code->lines.push_back(l);
      continue;
    }
    if (t.compare(0, 3, "```") == 0 || t.compare(0, 3, "~~~") == 0) {
      Block b;
      b.kind = Kind::Code;
      size_t k = 0;
      while (k < t.size() && t[k] == t[0]) k++;
      fence = t.substr(0, k);
      b.lang = trim(t.substr(k));
      b.open = true;
      out.push_back(b);
      code = &out.back();
      continue;
    }
    if (t.empty()) {
      if (!out.empty() && out.back().kind != Kind::Blank) out.push_back(Block{Kind::Blank});
      continue;
    }
    if (is_rule(t)) {
      out.push_back(Block{Kind::Rule});
      continue;
    }
    // a table: a row, then | --- | --- |
    if (t.find('|') != std::string::npos && i + 1 < lines.size() && is_table_separator(trim(lines[i + 1]))) {
      Block b;
      b.kind = Kind::Table;
      b.rows.emplace_back();
      for (auto &c : cells(t)) b.rows.back().push_back(parse_inline(c, false));
      for (auto &c : cells(lines[i + 1])) {
        bool l = !c.empty() && c.front() == ':', r = !c.empty() && c.back() == ':';
        b.align.push_back(l && r ? 'c' : r ? 'r' : 'l');
      }
      i++;
      while (i + 1 < lines.size() && trim(lines[i + 1]).find('|') != std::string::npos) {
        i++;
        b.rows.emplace_back();
        for (auto &c : cells(lines[i])) b.rows.back().push_back(parse_inline(c, false));
      }
      size_t cols = 0;
      for (auto &r : b.rows) cols = std::max(cols, r.size());
      for (auto &r : b.rows) r.resize(cols);
      b.align.resize(cols, 'l');
      out.push_back(b);
      continue;
    }
    Block b;
    size_t hashes = t.find_first_not_of('#');
    if (hashes > 0 && hashes <= 6 && hashes < t.size() && t[hashes] == ' ') {
      b.kind = Kind::Heading;
      b.level = (int)hashes;
      std::string h = trim(t.substr(hashes + 1));
      while (!h.empty() && h.back() == '#') h.pop_back(); // ## Title ##
      b.runs = parse_inline(trim(h), false);
      out.push_back(b);
      continue;
    }
    if (t[0] == '>') {
      b.kind = Kind::Quote;
      std::string q = t;
      while (!q.empty() && q[0] == '>') {
        b.level++;
        q = trim(q.substr(1));
      }
      b.runs = parse_inline(q, roleplay);
      out.push_back(b);
      continue;
    }
    int depth = std::min(4, indent_of(line) / 2);
    if ((t[0] == '-' || t[0] == '*' || t[0] == '+') && t.size() > 1 && t[1] == ' ') {
      std::string item = trim(t.substr(2));
      b.kind = Kind::Bullet;
      b.level = depth;
      if (item.size() >= 3 && item[0] == '[' && item[2] == ']' && (item[1] == ' ' || item[1] == 'x' || item[1] == 'X') &&
          (item.size() == 3 || item[3] == ' ')) {
        b.kind = Kind::Task;
        b.checked = item[1] != ' ';
        item = trim(item.substr(3));
      }
      b.runs = parse_inline(item, roleplay);
      out.push_back(b);
      continue;
    }
    if (std::isdigit((unsigned char)t[0])) {
      size_t d = t.find_first_not_of("0123456789");
      if (d != std::string::npos && d <= 9 && d + 1 < t.size() && (t[d] == '.' || t[d] == ')') && t[d + 1] == ' ') {
        b.kind = Kind::Numbered;
        b.level = depth;
        b.marker = t.substr(0, d + 1);
        b.runs = parse_inline(trim(t.substr(d + 2)), roleplay);
        out.push_back(b);
        continue;
      }
    }
    b.kind = Kind::Paragraph;
    b.runs = parse_inline(t, roleplay);
    out.push_back(b);
  }
  while (!out.empty() && out.back().kind == Kind::Blank) out.pop_back();
  if (!out.empty() && out.front().kind == Kind::Blank) out.erase(out.begin());
  return out;
}

} // namespace md
} // namespace aichat
