// fl-ai-chat: HTTP through the curl program, as every fldesktop app does.
// The URL and the headers (API keys) go to curl on its standard input as a
// config file, never in its arguments where other users could see them; a
// request body goes in a private temporary file. A request can be stopped
// from another thread.
#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <sys/types.h>
#include <utility>
#include <vector>

namespace aichat {

struct HttpRequest {
  std::string method = "GET";
  std::string url;
  std::vector<std::string> headers; // "Name: value"
  std::string body;                 // sent as is (with a Content-Type header for it)
  // multipart/form-data: (name, value); a value "@/path" sends that file,
  // "@/path;type=audio/mpeg" with that type
  std::vector<std::pair<std::string, std::string>> form;
  std::string output;  // save the reply here ("": HttpResponse::body)
  bool stream = false; // give the reply's lines to on_line as they come
  bool local = false;  // a server on this computer or network: plain http allowed
  int timeout = 900;   // seconds for the whole request
};

struct HttpResponse {
  int status = 0;    // the HTTP status; 0: no answer
  std::string body;  // the reply (also when streamed, up to 1 MB)
  std::string error; // curl's message when there was no answer
  bool cancelled = false;
  bool refused = false; // not sent: error is a whole sentence for the user
  bool ok() const { return status >= 200 && status < 300; }
};

// curl's config file for a request (url, headers) and its arguments
std::string curl_config(const HttpRequest &r);
std::vector<std::string> curl_args(const HttpRequest &r, const std::string &body_file, const std::string &out_file);
std::string curl_quote(const std::string &s);

class Http {
public:
  HttpResponse run(const HttpRequest &r, const std::function<void(const std::string &)> &on_line = nullptr);
  void cancel(); // any thread: stops the request that runs, and the ones after
  void reset();  // allows requests again
  bool cancelled() const { return cancel_; }

private:
  std::atomic<pid_t> pid_{0};
  std::atomic<bool> cancel_{false};
};

// A folder only this user can read, for request bodies and downloads
std::string private_tmp_dir();

// Server-sent events: feed it lines; it returns true when an event is complete
class SseParser {
public:
  bool feed(const std::string &line);
  std::string event, data; // of the complete event
  // whatever was pending when the stream ended (true: there was an event)
  bool finish();

private:
  std::string ev_, data_;
  bool have_ = false;
};

} // namespace aichat
