// fl-ai-chat: cards, prompts, request bodies, stream parsing, chat files
#include <algorithm>
#include <cstdlib>
#include <string>
#include <unistd.h>

#include "backend.h"
#include "card.h"
#include "codec.h"
#include "fld/util.h"
#include "http.h"
#include "markdown.h"
#include "prompt.h"
#include "store.h"
#include "test.h"
#include "transfer.h"

using namespace aichat;

// a 1x1 PNG
static std::string tiny_png() {
  static const unsigned char b[] = {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48,
                                    0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00,
                                    0x00, 0x1f, 0x15, 0xc4, 0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41, 0x54, 0x78,
                                    0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0, 0x1f, 0x00, 0x05, 0x00, 0x01, 0xff, 0x89, 0x99,
                                    0x3d, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};
  return std::string((const char *)b, sizeof b);
}

static void test_codec() {
  CHECK_EQ(base64_encode(""), std::string(""));
  CHECK_EQ(base64_encode("f"), std::string("Zg=="));
  CHECK_EQ(base64_encode("fo"), std::string("Zm8="));
  CHECK_EQ(base64_encode("foobar"), std::string("Zm9vYmFy"));
  std::string out;
  CHECK(base64_decode("Zm9v\nYmFy", out) && out == "foobar");
  CHECK(base64_decode("Zg==", out) && out == "f");
  CHECK(!base64_decode("Zg==Zg", out));
  CHECK(!base64_decode("Z!", out));
  std::string bin;
  for (int i = 0; i < 256; i++) bin += (char)i;
  CHECK(base64_decode(base64_encode(bin), out) && out == bin);
  CHECK_EQ(crc32("123456789"), 0xcbf43926u);
  // the IEND chunk's CRC is the well known one
  CHECK_EQ(crc32("IEND"), 0xae426082u);
  int w = 0, h = 0;
  CHECK(png_size(tiny_png(), w, h) && w == 1 && h == 1);
  std::string with = png_set_text(tiny_png(), {}, {{"chara", "abc"}, {"other", "x"}});
  auto t = png_text(with);
  CHECK_EQ(t.size(), (size_t)2);
  CHECK(t[0].first == "chara" && t[0].second == "abc");
  // replacing keeps one copy and the other chunks
  std::string again = png_set_text(with, {"chara"}, {{"chara", "def"}});
  t = png_text(again);
  CHECK_EQ(t.size(), (size_t)2);
  CHECK(t[0].first == "other" && t[1].second == "def");
  std::vector<std::pair<std::string, std::string>> chunks;
  CHECK(png_chunks(again, chunks) && chunks.back().first == "IEND");
  CHECK(png_set_text("not a png", {}, {}).empty());
  // a chunk longer than the file
  std::string bad = tiny_png();
  bad[11] = 0x7f;
  CHECK(!png_chunks(bad, chunks));
  CHECK_EQ(utf8_cut("héllo", 2), std::string("h"));
  CHECK_EQ(slug("Lady Ä. Smith!"), std::string("lady-smith"));
  CHECK_EQ(slug("!!!"), std::string("chat"));
  CHECK_EQ(mime_for("/a/b.PNG"), std::string("image/png"));
  CHECK(kind_for_mime(mime_for("x.mp3")) == Kind::Audio);
  CHECK(kind_for_mime(mime_for("x.pdf")) == Kind::Document);
  CHECK(kind_for_mime(mime_for("x.py")) == Kind::Document);
  CHECK(kind_for_mime(mime_for("x.exe")) == Kind::Other);
  CHECK_EQ(extension_for_mime("audio/mpeg"), std::string("mp3"));
}

static void test_cards() {
  // V1: the fields at the top
  Card c;
  std::string err;
  CHECK(read_card(R"({"name":"Ann","description":"A cat","first_mes":"Mew"})", c, err));
  CHECK_EQ(c.name, std::string("Ann"));
  CHECK_EQ(c.first_mes, std::string("Mew"));
  CHECK(!read_card(R"({"hello":1})", c, err));
  CHECK(!read_card("junk", c, err));

  // V2 with a lorebook and an unknown field that must survive
  const char *v2 = R"({"spec":"chara_card_v2","spec_version":"2.0","data":{"name":"Bo","description":"{{char}} is tall",
    "personality":"calm","scenario":"a ship","first_mes":"Hi {{user}}","mes_example":"<START>\n{{char}}: Ahoy",
    "alternate_greetings":["Yo","Hey"],"tags":["sea"],"creator":"me","extensions":{"x":{"y":1}},
    "character_book":{"name":"Lore","scan_depth":2,"token_budget":100,"entries":[
      {"keys":["kraken"],"content":"Krakens live below.","enabled":true,"insertion_order":5,"extensions":{}},
      {"keys":["gold"],"content":"Gold is cursed.","enabled":false,"insertion_order":1,"extensions":{}},
      {"keys":[],"content":"Always: the sea is cold.","constant":true,"insertion_order":1,"extensions":{}},
      {"keys":["map"],"secondary_keys":["x"],"selective":true,"content":"X marks it.","insertion_order":3}]}}})";
  CHECK(read_card(v2, c, err));
  CHECK_EQ(c.alternate_greetings.size(), (size_t)2);
  CHECK_EQ(c.book.size(), (size_t)4);
  CHECK(!c.book[1].enabled);
  CHECK(c.book[2].constant);
  CHECK_EQ(c.scan_depth, 2);
  std::string json = card_to_json(c);
  Card back;
  CHECK(parse_card_json(json, back, err));
  CHECK_EQ(back.name, std::string("Bo"));
  CHECK_EQ(back.book.size(), (size_t)4);
  CHECK(json.find("\"x\":{\"y\":1}") != std::string::npos);
  CHECK(json.find("chara_card_v2") != std::string::npos);
  CHECK(card_to_json(c, true).find("chara_card_v3") != std::string::npos);

  // in a PNG: V3 is read before V2
  c.name = "Bo3";
  std::string png = card_to_png(tiny_png(), c);
  CHECK(!png.empty());
  Card inpng;
  CHECK(read_card(png, inpng, err));
  CHECK_EQ(inpng.name, std::string("Bo3"));
  std::string only_v2 = png_set_text(tiny_png(), {}, {{"chara", base64_encode(v2)}});
  CHECK(read_card(only_v2, inpng, err));
  CHECK_EQ(inpng.name, std::string("Bo"));
  CHECK(!read_card(tiny_png(), inpng, err));

  // lorebook: constant, keyed, selective, disabled
  auto hits = lore_matches(c, {"the KRAKEN rises"});
  CHECK_EQ(hits.size(), (size_t)2);
  CHECK(hits[0]->constant && hits[1]->content == "Krakens live below.");
  CHECK_EQ(lore_matches(c, {"a map"}).size(), (size_t)1);
  CHECK_EQ(lore_matches(c, {"a map with an x", "gold"}).size(), (size_t)2);
  c.book[0].case_sensitive = true;
  CHECK_EQ(lore_matches(c, {"KRAKEN"}).size(), (size_t)1);
}

static Chat sample_chat() {
  Chat ch;
  auto add = [&](const char *role, const char *text) {
    Message m;
    m.role = role;
    m.text = text;
    ch.messages.push_back(m);
  };
  add("assistant", "Hi Zed");
  add("user", "Hello there");
  add("assistant", "How are you?");
  add("user", "Fine, and the kraken?");
  return ch;
}

static void test_prompt() {
  CHECK_EQ(macros("{{char}} meets {{USER}} <BOT>", "Bo", "Zed"), std::string("Bo meets Zed Bo"));
  Card c;
  std::string err;
  CHECK(read_card(R"({"name":"Bo","description":"{{char}} is tall","personality":"calm","scenario":"a ship",
    "mes_example":"<START>\n{{char}}: Ahoy","post_history_instructions":"Be brief, {{user}}.",
    "character_book":{"entries":[{"keys":["kraken"],"content":"Krakens live below."}]}})",
                  c, err));
  Persona me{"Zed", "A sailor"};
  Chat ch = sample_chat();
  Message e;
  e.role = "assistant";
  e.error = true;
  e.text = "failed";
  ch.messages.push_back(e);
  Prompt p = build_prompt(ch, &c, me, Task::Reply, 0, 0);
  CHECK(p.system.find("Bo is tall") != std::string::npos);
  CHECK(p.system.find("Bo's personality: calm") != std::string::npos);
  CHECK(p.system.find("Scenario: a ship") != std::string::npos);
  CHECK(p.system.find("About Zed: A sailor") != std::string::npos);
  CHECK(p.system.find("Krakens live below.") != std::string::npos);
  CHECK(p.system.find("Bo: Ahoy") != std::string::npos);
  CHECK(p.system.find("<START>") == std::string::npos);
  CHECK_EQ(p.after, std::string("Be brief, Zed."));
  CHECK_EQ(p.turns.size(), (size_t)4); // the failure is not sent
  CHECK_EQ(p.turns[0].name, std::string("Bo"));

  // a card's own system prompt, with {{original}}
  c.system_prompt = "Dark. {{original}}";
  p = build_prompt(ch, &c, me, Task::Reply, 0, 0);
  CHECK(fld::starts_with(p.system, "Dark. Write Bo's next reply"));

  // trimming keeps the newest and at least one
  p = build_prompt(ch, &c, me, Task::Reply, 1, 0);
  CHECK_EQ(p.turns.size(), (size_t)1);
  CHECK_EQ(p.turns[0].text, std::string("Fine, and the kraken?"));
  CHECK_EQ(p.dropped, 3);

  // instruct templates
  c.system_prompt.clear();
  p = build_prompt(ch, &c, me, Task::Reply, 0, 0);
  std::vector<std::string> stop;
  std::string raw = to_raw(p, find_template("chatml"), Task::Reply, stop);
  CHECK(fld::starts_with(raw, "<|im_start|>system\n"));
  CHECK(raw.find("<|im_start|>user\nZed: Fine, and the kraken?<|im_end|>\n") != std::string::npos);
  CHECK(fld::ends_with(raw, "<|im_start|>system\nBe brief, Zed.<|im_end|>\n<|im_start|>assistant\nBo:"));
  CHECK(std::find(stop.begin(), stop.end(), "\nZed:") != stop.end());
  CHECK(std::find(stop.begin(), stop.end(), "<|im_end|>") != stop.end());
  for (auto &t : templates()) {
    std::string r = to_raw(p, t, Task::Reply, stop);
    CHECK(r.find("Fine, and the kraken?") != std::string::npos);
    CHECK(!stop.empty());
  }
  CHECK_EQ(find_template("nope").id, std::string("chatml"));

  // continuing: the last reply stays open, no instruction turn
  Chat ch2 = sample_chat();
  ch2.messages.pop_back();
  p = build_prompt(ch2, &c, me, Task::Continue, 0, 0);
  CHECK(!p.turns.back().source); // chat services get an instruction
  raw = to_raw(p, find_template("llama3"), Task::Continue, stop);
  CHECK(fld::ends_with(raw, "<|start_header_id|>assistant<|end_header_id|>\n\nBo: How are you?"));
  CHECK(raw.find("[Continue") == std::string::npos);

  // impersonating: ends with the user's prefix
  p = build_prompt(ch, &c, me, Task::Impersonate, 0, 0);
  CHECK(p.turns.back().text.find("Write Zed's next message") != std::string::npos);
  raw = to_raw(p, find_template("alpaca"), Task::Impersonate, stop);
  CHECK(fld::ends_with(raw, "### Instruction:\nZed:"));
  CHECK(std::find(stop.begin(), stop.end(), "\nBo:") != stop.end());

  // a plain chat: no names unless the template wants them
  Chat plain = sample_chat();
  plain.system = "Be helpful.";
  p = build_prompt(plain, nullptr, Persona(), Task::Reply, 0, 0);
  CHECK_EQ(p.system, std::string("Be helpful."));
  raw = to_raw(p, find_template("chatml"), Task::Reply, stop);
  CHECK(raw.find("User:") == std::string::npos);
  CHECK(fld::ends_with(raw, "<|im_start|>assistant\n"));
  raw = to_raw(p, find_template("plain"), Task::Reply, stop);
  CHECK(raw.find("User: Hello there\n") != std::string::npos);
  CHECK(fld::ends_with(raw, "Assistant:"));
}

static void test_sse() {
  SseParser s;
  CHECK(!s.feed(": keep-alive"));
  CHECK(!s.feed("event: content_block_delta"));
  CHECK(!s.feed("data: {\"a\":1}"));
  CHECK(s.feed(""));
  CHECK_EQ(s.event, std::string("content_block_delta"));
  CHECK_EQ(s.data, std::string("{\"a\":1}"));
  CHECK(!s.feed("data:x"));
  CHECK(!s.feed("data: y"));
  CHECK(s.feed(""));
  CHECK_EQ(s.event, std::string("message"));
  CHECK_EQ(s.data, std::string("x\ny"));
  CHECK(!s.feed(""));
  CHECK(!s.feed("data: last"));
  CHECK(s.finish() && s.data == "last");

  ThinkSplit t;
  std::string text, th;
  for (const char *piece : {" <thi", "nk>plan", "ning</th", "ink>\n\nAnswer", " here"}) t.add(piece, text, th);
  t.finish(text, th);
  CHECK_EQ(th, std::string("planning"));
  CHECK_EQ(text, std::string("Answer here"));
  ThinkSplit t2;
  text.clear();
  th.clear();
  t2.add("<b>Bold</b>", text, th);
  t2.finish(text, th);
  CHECK_EQ(text, std::string("<b>Bold</b>"));
  CHECK(th.empty());
}

static std::vector<PTurn> turns_with_files() {
  std::vector<PTurn> t(2);
  t[0].role = "user";
  t[0].parts = {{Part::Image, "", "image/png", "a.png", "AAAA"},
                {Part::Pdf, "", "application/pdf", "d.pdf", "BBBB"},
                {Part::Text, "What is this?", "", "", ""}};
  t[1].role = "assistant";
  t[1].parts = {{Part::Text, "A picture.", "", "", ""}};
  return t;
}

static void test_openai() {
  BackendConfig c = config_from_preset(*find_preset("openai"), "OpenAI");
  CHECK(can(c, Mode::Image) && can(c, Mode::Speech) && !can(c, Mode::Audio));
  CHECK_EQ(join_url("https://x/v1/", "/models"), std::string("https://x/v1/models"));
  fld::Json m = openai_messages("Sys", turns_with_files(), "After");
  std::string d = m.dump();
  CHECK_EQ(m.items().size(), (size_t)3); // system, user (with the after note), assistant
  CHECK(d.find("data:image/png;base64,AAAA") != std::string::npos);
  CHECK(d.find("\"file_data\":\"data:application/pdf;base64,BBBB\"") != std::string::npos);
  CHECK_EQ(m.items()[2]["content"].as_string(), std::string("A picture."));
  CHECK(m.items()[1].dump().find("\"text\":\"After\"") != std::string::npos);
  Params p;
  p.max_tokens = 100;
  p.temperature = 0.5;
  p.top_k = 40;
  fld::Json b = openai_chat_body(c, "gpt-x", p, m);
  CHECK_EQ((int)b["max_completion_tokens"].as_number(), 100);
  CHECK(!b.has("top_k")); // not for cloud services
  CHECK(b["stream"].as_bool());
  BackendConfig local = config_from_preset(*find_preset("local"), "Local");
  b = openai_chat_body(local, "m", p, m);
  CHECK_EQ((int)b["max_tokens"].as_number(), 100);
  CHECK_EQ((int)b["top_k"].as_number(), 40);
  CHECK(!b.has("top_p"));

  std::string text, reasoning, finish, err;
  CHECK(openai_delta(R"({"choices":[{"delta":{"content":"Hel","reasoning_content":"hmm"}}]})", text, reasoning, finish,
                     err));
  CHECK(openai_delta(R"({"choices":[{"delta":{"content":"lo"},"finish_reason":"length"}]})", text, reasoning, finish,
                     err));
  CHECK_EQ(text, std::string("Hello"));
  CHECK_EQ(reasoning, std::string("hmm"));
  CHECK_EQ(finish, std::string("length"));
  CHECK(openai_delta(R"({"error":{"message":"bad key"}})", text, reasoning, finish, err));
  CHECK_EQ(err, std::string("bad key"));
  CHECK(!openai_delta("[DONE]", text, reasoning, finish, err));
  // a reply that was not streamed
  text.clear();
  CHECK(openai_delta(R"({"choices":[{"message":{"content":"Whole"}}]})", text, reasoning, finish, err));
  CHECK_EQ(text, std::string("Whole"));

  // the key goes in a header, through curl's config, never its arguments
  c.key = "sk-secret";
  HttpRequest r;
  r.url = "https://api.openai.com/v1/models";
  r.headers = auth_headers(c);
  std::string conf = curl_config(r);
  CHECK(conf.find("header = \"Authorization: Bearer sk-secret\"") != std::string::npos);
  for (auto &a : curl_args(r, "/tmp/b", ""))
    CHECK(a.find("sk-secret") == std::string::npos && a.find("api.openai.com") == std::string::npos);
  CHECK_EQ(curl_quote("a\"b\\c\nd"), std::string("\"a\\\"b\\\\cd\""));
  auto args = curl_args(r, "", "");
  CHECK(std::find(args.begin(), args.end(), "=https") != args.end());
  r.local = true;
  args = curl_args(r, "", "");
  CHECK(std::find(args.begin(), args.end(), "=http,https") != args.end());
  r.form = {{"file", "@/a;b.wav;type=audio/wav"}, {"model", "@not-a-file"}};
  args = curl_args(r, "", "");
  CHECK(std::find(args.begin(), args.end(), "file=@\"/a;b.wav\";type=audio/wav") != args.end());

  HttpResponse e;
  e.status = 401;
  e.body = R"({"error":{"message":"Incorrect API key"}})";
  CHECK_EQ(error_message(e), std::string("The API key was refused: Incorrect API key."));
  e.status = 0;
  e.error = "Could not resolve host";
  CHECK(error_message(e).find("Could not resolve host") != std::string::npos);

  CHECK(same_origin("https://api.openai.com/files/x.png", "https://api.openai.com/v1"));
  CHECK(same_origin("https://API.openai.com", "https://api.openai.com/v1"));
  CHECK(!same_origin("https://api.openai.com.evil.example/x.png", "https://api.openai.com/v1"));
  CHECK(!same_origin("https://api.openai.com@evil.example/x.png", "https://api.openai.com/v1"));
  CHECK(!same_origin("http://api.openai.com/x.png", "https://api.openai.com/v1"));
  CHECK(!same_origin("https://api.openai.com:8443/x", "https://api.openai.com/v1"));

  // a cloud service is never reached over plain HTTP: refused before curl runs
  Http h;
  HttpRequest plain;
  plain.url = "http://api.example.com/v1/models";
  HttpResponse pr = h.run(plain);
  CHECK(pr.status == 0 && error_message(pr).find("https://") != std::string::npos);
}

static void test_anthropic() {
  CHECK(claude_modern("claude-opus-5-5") && claude_modern("claude-haiku-5-5") && claude_modern("claude-opus-4-8"));
  CHECK(!claude_modern("claude-3-5-sonnet-20241022") && !claude_modern("claude-haiku-4-5"));
  CHECK(claude_fallbacks("claude-opus-5-5") && claude_fallbacks("claude-opus-5") &&
        !claude_fallbacks("claude-haiku-5-5"));
  Params p;
  p.temperature = 0.3; // never sent: API version 2026-10-21 refuses it
  p.effort = "high";
  auto turns = turns_with_files();
  turns.erase(turns.begin()); // starts with the assistant
  fld::Json b = anthropic_body("claude-opus-5-5", p, "Sys", turns, "After");
  const auto &msgs = b["messages"].items();
  CHECK_EQ(msgs.size(), (size_t)3); // the start note, the reply, the after note
  CHECK_EQ(msgs.front()["role"].as_string(), std::string("user"));
  CHECK_EQ(msgs.back()["role"].as_string(), std::string("user"));
  CHECK(!b.has("temperature"));
  CHECK_EQ(b["thinking"]["type"].as_string(), std::string("adaptive"));
  CHECK_EQ(b["thinking"]["block_binding"]["prefix_mismatch_behavior"].as_string(), std::string("drop_block"));
  CHECK_EQ(b["output_config"]["effort"].as_string(), std::string("high"));
  CHECK_EQ(b["fallbacks"].as_string(), std::string("default"));
  CHECK_EQ((int)b["max_tokens"].as_number(), 64000);
  b = anthropic_body("claude-haiku-4-5", p, "", turns_with_files(), "");
  CHECK(!b.has("thinking") && !b.has("fallbacks") && !b.has("system"));
  std::string d = b.dump();
  CHECK(d.find("\"type\":\"image\"") != std::string::npos);
  CHECK(d.find("\"type\":\"document\"") != std::string::npos);
  CHECK(d.find("\"media_type\":\"application/pdf\"") != std::string::npos);

  // the stream rebuilds the blocks, thinking and signature included
  ClaudeStream cs;
  std::string text, th;
  cs.event("message_start", R"({"type":"message_start","message":{"id":"m"}})", text, th);
  cs.event("", R"({"type":"content_block_start","index":0,"content_block":{"type":"thinking","thinking":""}})", text,
           th);
  cs.event("", R"({"type":"content_block_delta","index":0,"delta":{"type":"thinking_delta","thinking":"Let me"}})",
           text, th);
  cs.event("", R"({"type":"content_block_delta","index":0,"delta":{"type":"signature_delta","signature":"SIG"}})", text,
           th);
  cs.event("", R"({"type":"content_block_stop","index":0})", text, th);
  cs.event("", R"({"type":"content_block_start","index":1,"content_block":{"type":"text","text":""}})", text, th);
  cs.event("", R"({"type":"content_block_delta","index":1,"delta":{"type":"text_delta","text":"Hi"}})", text, th);
  cs.event("", R"({"type":"content_block_delta","index":1,"delta":{"type":"text_delta","text":"!"}})", text, th);
  cs.event("", R"({"type":"message_delta","delta":{"stop_reason":"end_turn"}})", text, th);
  CHECK_EQ(text, std::string("Hi!"));
  CHECK_EQ(th, std::string("Let me"));
  CHECK_EQ(cs.stop_reason, std::string("end_turn"));
  std::string blocks = cs.blocks_json();
  CHECK(blocks.find("\"signature\":\"SIG\"") != std::string::npos);
  CHECK(blocks.find("\"text\":\"Hi!\"") != std::string::npos);
  cs.event("error", R"({"type":"error","error":{"type":"overloaded_error","message":"Overloaded"}})", text, th);
  CHECK_EQ(cs.error, std::string("Overloaded"));

  // Claude's reply goes back as it came while it is not edited
  Message reply;
  reply.role = "assistant";
  reply.text = "Hi!";
  reply.blocks = blocks;
  reply.blocks_model = "claude-opus-5-5";
  reply.blocks_version = 0;
  std::vector<PTurn> t(2);
  t[0].role = "user";
  t[0].parts = {{Part::Text, "Hello", "", "", ""}};
  t[1].role = "assistant";
  t[1].source = &reply;
  t[1].parts = {{Part::Text, "Hi!", "", "", ""}};
  b = anthropic_body("claude-opus-5-5", Params(), "", t, "");
  CHECK(b.dump().find("SIG") != std::string::npos);
  b = anthropic_body("claude-sonnet-5-5", Params(), "", t, ""); // another model: as text
  CHECK(b.dump().find("SIG") == std::string::npos);
  reply.add_version("Hello again");
  b = anthropic_body("claude-opus-5-5", Params(), "", t, ""); // another version: as text
  CHECK(b.dump().find("SIG") == std::string::npos);

  BackendConfig c = config_from_preset(*find_preset("anthropic"), "Claude");
  c.key = "k";
  auto h = auth_headers(c);
  CHECK(std::find(h.begin(), h.end(), "x-api-key: k") != h.end());
  CHECK(std::find(h.begin(), h.end(), "anthropic-version: 2026-10-21") != h.end());
}

static void test_local_and_horde() {
  Params p;
  p.rep_pen = 1.1;
  fld::Json k = kobold_body("PROMPT", p, {"\nZed:"}, {"IMG"}, 8192);
  CHECK_EQ(k["prompt"].as_string(), std::string("PROMPT"));
  CHECK_EQ((int)k["max_length"].as_number(), 512);
  CHECK_EQ((int)k["max_context_length"].as_number(), 8192);
  CHECK_EQ(k["stop_sequence"].items()[0].as_string(), std::string("\nZed:"));
  CHECK_EQ(k["images"].items()[0].as_string(), std::string("IMG"));
  CHECK(!k.has("temperature"));

  Job job;
  job.cfg = config_from_preset(*find_preset("automatic1111"), "A1111");
  job.text = "a cat";
  job.model = "sdxl.safetensors";
  job.params.negative = "blurry";
  job.params.seed = 42;
  fld::Json a = a1111_body(job, "");
  CHECK_EQ(a["negative_prompt"].as_string(), std::string("blurry"));
  CHECK_EQ((long long)a["seed"].as_number(), 42LL);
  CHECK_EQ(a["override_settings"]["sd_model_checkpoint"].as_string(), std::string("sdxl.safetensors"));
  CHECK(!a.has("init_images"));
  a = a1111_body(job, "INIT");
  CHECK_EQ(a["init_images"].items()[0].as_string(), std::string("INIT"));

  BackendConfig horde = config_from_preset(*find_preset("horde"), "AI Horde");
  CHECK_EQ(horde.key, std::string("0000000000"));
  fld::Json ht = horde_text_body("P", p, {"</s>"}, "koboldcpp/x");
  CHECK_EQ((int)ht["params"]["max_length"].as_number(), 300);
  CHECK_EQ(ht["models"].items()[0].as_string(), std::string("koboldcpp/x"));
  p.max_tokens = 2000;
  CHECK_EQ((int)horde_text_body("P", p, {}, "")["params"]["max_length"].as_number(), 512);
  job.params.width = 700;
  fld::Json hi = horde_image_body(job, "SRC");
  CHECK_EQ(hi["prompt"].as_string(), std::string("a cat ### blurry"));
  CHECK_EQ((int)hi["params"]["width"].as_number(), 640);
  CHECK_EQ(hi["params"]["seed"].as_string(), std::string("42"));
  CHECK_EQ(hi["source_processing"].as_string(), std::string("img2img"));
  fld::Json st;
  fld::Json::parse(R"({"queue_position":3,"wait_time":40,"processing":0})", st);
  CHECK_EQ(horde_wait_text(st), std::string("In the queue: number 3, about 40 s"));
  fld::Json::parse(R"({"processing":1})", st);
  CHECK(horde_wait_text(st).find("working") != std::string::npos);
  fld::Json::parse(R"({"is_possible":false})", st);
  CHECK(horde_wait_text(st).find("No volunteer") != std::string::npos);
}

static void test_comfy() {
  fld::Json w;
  CHECK(fld::Json::parse(R"({"3":{"class_type":"KSampler","inputs":{"seed":"%seed%","steps":"%steps%","model":["4",0]}},
    "4":{"inputs":{"ckpt_name":"%model%"}},"6":{"inputs":{"text":"photo of %prompt%, sharp"}},
    "9":{"inputs":{"image":"%image%","w":"%width%"}}})",
                         w));
  ComfyValues v;
  v.prompt = "a \"cat\"";
  v.model = "m.safetensors";
  v.seed = 123456789012LL;
  v.steps = 30;
  v.width = 832;
  v.image = "in/x.png";
  fld::Json f = comfy_fill(w, v);
  CHECK_EQ((long long)f["3"]["inputs"]["seed"].as_number(), 123456789012LL);
  CHECK_EQ((int)f["3"]["inputs"]["steps"].as_number(), 30);
  CHECK_EQ(f["3"]["inputs"]["model"].items()[0].as_string(), std::string("4"));
  CHECK_EQ(f["4"]["inputs"]["ckpt_name"].as_string(), std::string("m.safetensors"));
  CHECK_EQ(f["6"]["inputs"]["text"].as_string(), std::string("photo of a \"cat\", sharp"));
  CHECK_EQ(f["9"]["inputs"]["image"].as_string(), std::string("in/x.png"));
  CHECK_EQ((int)f["9"]["inputs"]["w"].as_number(), 832);
  fld::Json h;
  CHECK(fld::Json::parse(R"({"outputs":{"9":{"images":[{"filename":"a.png","subfolder":"","type":"output"}]},
    "10":{"images":[{"filename":"p.png","subfolder":"","type":"temp"}]},
    "13":{"audio":[{"filename":"s.flac","subfolder":"audio","type":"output"}]}},"status":{"completed":true}})",
                         h));
  auto outs = comfy_outputs(h);
  CHECK_EQ(outs.size(), (size_t)2);
  CHECK(outs[1].filename == "s.flac" || outs[0].filename == "s.flac");
  CHECK(fld::Json::parse(R"({"outputs":{"10":{"images":[{"filename":"p.png","subfolder":"","type":"temp"}]}}})", h));
  CHECK_EQ(comfy_outputs(h).size(), (size_t)1);
  CHECK_EQ(url_encode("a b/c.png"), std::string("a%20b%2Fc.png"));
}

static void test_store() {
  char tmpl[] = "/tmp/fl-ai-chat-test-XXXXXX";
  std::string dir = mkdtemp(tmpl);
  Chat c = sample_chat();
  c.backend = "Claude";
  c.model = "claude-opus-5-5";
  c.mode = Mode::Image;
  c.params.temperature = 0.7;
  c.params.seed = 99;
  c.messages[2].add_version("Better?");
  c.messages[2].reasoning = "think";
  c.messages[2].blocks = "[]";
  c.messages[2].blocks_model = "m";
  c.messages[2].blocks_version = 1;
  Attachment a = attachment_for("/x/y.png");
  c.messages[1].files.push_back(a);
  CHECK(save_chat(c, dir));
  CHECK(!c.id.empty());
  CHECK_EQ(c.title, std::string("Hello there"));
  Chat back;
  CHECK(load_chat(dir, c.id, back));
  CHECK(back.mode == Mode::Image);
  CHECK_EQ(back.params.seed, 99LL);
  CHECK_NEAR(back.params.temperature, 0.7);
  CHECK_EQ(back.messages.size(), (size_t)4);
  CHECK_EQ(back.messages[2].text, std::string("Better?"));
  CHECK_EQ(back.messages[2].count(), 2);
  CHECK_EQ(back.messages[2].blocks_version, 1);
  CHECK(back.messages[1].files.size() == 1 && back.messages[1].files[0].kind == Kind::Image);
  back.messages[2].show_version(0);
  CHECK_EQ(back.messages[2].text, std::string("How are you?"));
  auto list = list_chats(dir);
  CHECK(list.size() == 1 && list[0].id == c.id);

  // settings: services without their keys
  Settings s = load_settings(dir + "/none.ini");
  CHECK(s.backends.size() == 3 && s.backends[0].type == Type::Horde);
  CHECK(s.backends[0].key.empty());
  BackendConfig cl = config_from_preset(*find_preset("anthropic"), "My Claude");
  cl.key = "sk-ant-secret";
  s.backends.push_back(cl);
  s.persona.name = "Zed";
  s.persona.description = "line1\nline2";
  CHECK(save_settings(s, dir + "/ai.ini"));
  std::string ini;
  fld::read_file(dir + "/ai.ini", ini);
  CHECK(ini.find("sk-ant-secret") == std::string::npos);
  Settings s2 = load_settings(dir + "/ai.ini");
  CHECK_EQ(s2.backends.size(), (size_t)4);
  BackendConfig *found = find_backend(s2, "My Claude");
  CHECK(found && found->type == Type::Anthropic && found->model == "claude-opus-5-5");
  CHECK_EQ(s2.persona.description, std::string("line1\nline2"));

  // characters: JSON, then with a picture
  Card card;
  card.name = "Bo";
  card.first_mes = "Hi";
  std::string file, err, png;
  CHECK(save_character(dir + "/chars", card, "", file, err));
  CHECK(fld::ends_with(file, ".json"));
  CHECK(save_character(dir + "/chars", card, tiny_png(), file, err));
  CHECK(fld::ends_with(file, ".png"));
  auto chars = list_characters(dir + "/chars");
  CHECK(chars.size() == 1 && chars[0].name == "Bo");
  Card loaded;
  CHECK(load_character(dir + "/chars/" + file, loaded, png, err));
  CHECK(!png.empty() && loaded.first_mes == "Hi");

  // documents become text
  std::string text;
  fld::write_file(dir + "/n.txt", "hello doc");
  CHECK(document_text(dir + "/n.txt", "text/plain", text, err) && text == "hello doc");
  fld::write_file(dir + "/p.html", "<p>One &amp; two</p><p>Three</p>");
  CHECK(document_text(dir + "/p.html", "text/html", text, err));
  CHECK(text.find("One & two") != std::string::npos && text.find("Three") != std::string::npos);
  fld::write_file(dir + "/e.txt", " \n");
  CHECK(!document_text(dir + "/e.txt", "text/plain", text, err));

  std::string out;
  fld::run_capture({"rm", "-rf", dir}, out);
}

static void test_markdown() {
  using namespace aichat::md;
  namespace md = aichat::md;
  // emphasis, code, strike and links
  Runs r = parse_inline("a **b** *c* ***d*** `e*f` ~~g~~ [h](https://x.org/h) https://y.org/i.");
  auto find = [&](const std::string &t) -> const Run * {
    for (auto &x : r)
      if (x.text == t) return &x;
    return nullptr;
  };
  CHECK(find("b") && find("b")->style == Bold);
  CHECK(find("c") && find("c")->style == Italic);
  CHECK(find("d") && find("d")->style == (Bold | Italic));
  CHECK(find("e*f") && find("e*f")->style == Code);
  CHECK(find("g") && find("g")->style == Strike);
  CHECK(find("h") && find("h")->style == Link && find("h")->url == "https://x.org/h");
  CHECK(find("https://y.org/i") && find("https://y.org/i")->url == "https://y.org/i"); // the full stop is not part of it
  CHECK_EQ(plain(r), std::string("a b c d e*f g h https://y.org/i."));
  // not emphasis: 2 * 3, snake_case, \*escaped\*, a link to something that is not the web
  CHECK_EQ(parse_inline("2 * 3 * 4").size(), (size_t)1);
  CHECK_EQ(parse_inline("snake_case_name").size(), (size_t)1);
  CHECK_EQ(plain(parse_inline("\\*not\\*")), std::string("*not*"));
  CHECK_EQ(parse_inline("[x](javascript:alert(1))").size(), (size_t)1);
  // role-play: speech and actions
  Runs rp = parse_inline("*waves* \"Hello,\" she says.", true);
  CHECK(rp.size() >= 3 && rp[0].text == "waves" && (rp[0].style & Action));
  bool speech = false;
  for (auto &x : rp) speech = speech || (x.text == "\"Hello,\"" && x.style == Speech);
  CHECK(speech);
  // blocks
  auto b = parse("# Title\n\nText\n- one\n  - two\n- [x] done\n3. three\n> quoted\n---\n```cpp\nint x;\n```\n"
                 "| A | B |\n|---|--:|\n| 1 | 2 |\n| 3 |\n\n```\nopen");
  std::vector<md::Kind> kinds;
  for (auto &x : b) kinds.push_back(x.kind);
  std::vector<md::Kind> want = {md::Kind::Heading, md::Kind::Blank,  md::Kind::Paragraph, md::Kind::Bullet, md::Kind::Bullet,
                            md::Kind::Task,    md::Kind::Numbered, md::Kind::Quote,   md::Kind::Rule,   md::Kind::Code,
                            md::Kind::Table,   md::Kind::Blank,  md::Kind::Code};
  CHECK(kinds == want);
  if (kinds == want) {
    CHECK_EQ(b[0].level, 1);
    CHECK_EQ(b[4].level, 1); // the nested item
    CHECK(b[5].checked);
    CHECK_EQ(b[6].marker, std::string("3."));
    CHECK(b[9].lang == "cpp" && b[9].lines.size() == 1 && !b[9].open);
    CHECK(b[10].rows.size() == 3 && b[10].rows[2].size() == 2); // short rows are filled out
    CHECK(b[10].align.size() == 2 && b[10].align[1] == 'r');
    CHECK(b[12].open && b[12].lines.size() == 1);
  }
  CHECK(parse("").empty());
}

static void test_story() {
  Chat ch = sample_chat();
  ch.memory = "The kraken sleeps.";
  ch.note = "Keep it short.";
  ch.note_depth = 2;
  Persona me;
  me.name = "Zed";
  Prompt p = build_prompt(ch, nullptr, me, Task::Reply, 0, 0);
  CHECK(p.system.find("The kraken sleeps.") != std::string::npos);
  // two messages from the end: the user's message there gets the note
  CHECK(p.turns.size() == 4 && p.turns[1].text == "Hello there\n\n[Keep it short.]");
  CHECK(p.turns[3].text == "Fine, and the kraken?");
  ch.note_depth = 0;
  p = build_prompt(ch, nullptr, me, Task::Reply, 0, 0);
  CHECK(fld::ends_with(p.turns[3].text, "[Keep it short.]"));
  // a card's own note (SillyTavern's depth prompt)
  Card card;
  std::string err;
  CHECK(read_card(R"({"spec":"chara_card_v2","data":{"name":"Bo","description":"d",
    "extensions":{"depth_prompt":{"prompt":"{{char}} is grumpy.","depth":0}}}})",
                  card, err));
  ch.note.clear();
  p = build_prompt(ch, &card, me, Task::Reply, 0, 0);
  CHECK(fld::ends_with(p.turns.back().text, "[Bo is grumpy.]"));
  // replies made clean
  CHECK_EQ(clean_reply("I nod.\nZed: and I speak for you", "Zed", false), std::string("I nod."));
  CHECK_EQ(clean_reply("She smiles. \"Come in.\" Then she", "", true), std::string("She smiles. \"Come in.\""));
  CHECK_EQ(clean_reply("*waves* Hello there!* and", "", true), std::string("*waves* Hello there!*"));
  CHECK_EQ(clean_reply("no end at all", "", true), std::string("no end at all"));
}

static void test_transfer() {
  char tmpl[] = "/tmp/fl-ai-chat-transfer-XXXXXX";
  std::string dir = mkdtemp(tmpl);
  Chat c = sample_chat();
  c.title = "Sea / story";
  c.memory = "mem";
  c.note = "note";
  c.note_depth = 3;
  c.messages[2].add_version("Better?");
  c.messages[2].reasoning = "hmm";
  fld::write_file(dir + "/pic.png", tiny_png());
  Attachment a = attachment_for(dir + "/pic.png");
  c.messages[2].files.push_back(a);
  fld::write_file(dir + "/card.json", R"({"spec":"chara_card_v2","data":{"name":"Bo","description":"d"}})");

  // the archive: the chat, its picture and its card come back
  std::string err;
  CHECK(export_archive(c, dir + "/card.json", dir + "/chat.zip", err));
  Imported im;
  CHECK(import_archive(dir + "/chat.zip", dir + "/media", im, err));
  CHECK_EQ(im.chat.messages.size(), (size_t)4);
  CHECK_EQ(im.chat.memory, std::string("mem"));
  CHECK_EQ(im.chat.messages[2].count(), 2);
  CHECK(im.chat.messages[2].files.size() == 1 && im.chat.messages[2].files[0].kind == Kind::Image);
  if (!im.chat.messages[2].files.empty()) {
    std::string back;
    CHECK(fld::read_file(im.chat.messages[2].files[0].path, back) && back == tiny_png());
    CHECK(fld::starts_with(im.chat.messages[2].files[0].path, dir + "/media/"));
  }
  CHECK(im.card_bytes.find("\"Bo\"") != std::string::npos);
  CHECK(!import_archive(dir + "/card.json", dir + "/media2", im, err)); // not an archive

  // SillyTavern: versions, thinking and the note survive
  std::string jsonl = export_st_jsonl(c, "Zed", "Bo");
  CHECK(jsonl.find("\"user_name\":\"Zed\"") != std::string::npos);
  Imported st;
  CHECK(import_st_jsonl(jsonl, st, err));
  CHECK_EQ(st.card_name, std::string("Bo"));
  CHECK_EQ(st.chat.note, std::string("note"));
  CHECK_EQ(st.chat.note_depth, 3);
  CHECK(st.chat.messages.size() == 4 && st.chat.messages[1].role == "user" && st.chat.messages[1].name == "Zed");
  CHECK(st.chat.messages[2].count() == 2 && st.chat.messages[2].text == "Better?");
  CHECK_EQ(st.chat.messages[2].reasoning, std::string("hmm"));
  // as SillyTavern writes them
  CHECK(import_st_jsonl(R"({"user_name":"You","character_name":"Seraphina","create_date":"2024-5-1 @12h 00m 00s 000ms","chat_metadata":{}}
{"name":"Seraphina","is_user":false,"is_system":false,"send_date":"May 1, 2024 12:00pm","mes":"Hi","swipes":["Hi","Hey"],"swipe_id":1,"extra":{}}
{"name":"You","is_user":true,"send_date":1714564800000,"mes":"Hello","extra":{}})",
                        st, err));
  CHECK(st.chat.messages.size() == 2 && st.chat.messages[0].text == "Hey" && st.chat.messages[1].time == 1714564800);
  CHECK(!import_st_jsonl("not json", st, err));
  CHECK(!import_st_jsonl("{\"user_name\":\"x\"}", st, err)); // no messages

  // Markdown
  std::vector<std::pair<std::string, std::string>> copies;
  std::string md = export_markdown(c, "Zed", "Bo", "Sea_files", copies);
  CHECK(md.find("# Sea / story") == 0);
  CHECK(md.find("**Zed**") != std::string::npos && md.find("![pic.png](Sea_files/pic.png)") != std::string::npos);
  CHECK(copies.size() == 1 && copies[0].second == "pic.png");
  CHECK_EQ(safe_file_name("../../etc/passwd"), std::string("passwd"));
  CHECK_EQ(safe_file_name(".hidden"), std::string("hidden"));
  CHECK_EQ(safe_file_name("a:b?.png"), std::string("ab.png"));
  std::string out;
  fld::run_capture({"rm", "-rf", "--", dir}, out);
}

int main() {
  test_markdown();
  test_story();
  test_transfer();
  test_codec();
  test_cards();
  test_prompt();
  test_sse();
  test_openai();
  test_anthropic();
  test_local_and_horde();
  test_comfy();
  test_store();
  return test_result("ai-chat");
}
