// fl-ai-chat: base64, CRC-32, PNG text chunks and other byte work
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace aichat {

std::string base64_encode(const std::string &data);
// Skips white space; false when anything else is not base64
bool base64_decode(const std::string &text, std::string &out);
uint32_t crc32(const std::string &data, uint32_t crc = 0);

// PNG chunks: (type, data) in file order; false when it is not a PNG
bool png_chunks(const std::string &png, std::vector<std::pair<std::string, std::string>> &chunks);
// The tEXt chunks of a PNG (keyword, text)
std::vector<std::pair<std::string, std::string>> png_text(const std::string &png);
// The PNG with its tEXt chunks named in `drop` removed and `add` written
// before IEND; "" when png is not a PNG.
std::string png_set_text(const std::string &png, const std::vector<std::string> &drop,
                         const std::vector<std::pair<std::string, std::string>> &add);
// The width and height a PNG says it has (false: not a PNG)
bool png_size(const std::string &png, int &w, int &h);

// The text with every occurrence of `from` replaced
std::string replace_all(std::string s, const std::string &from, const std::string &to);
// Case-insensitive (ASCII) search
bool contains_nocase(const std::string &hay, const std::string &needle);
// Cut to at most n bytes without splitting a UTF-8 character
std::string utf8_cut(const std::string &s, size_t n);
// A file name made of the text (letters, digits, '-'), at most 40 bytes
std::string slug(const std::string &text);
// A new id: time and random digits
std::string new_id();

} // namespace aichat
