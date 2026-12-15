// fl-ai-chat: jobs (replies, pictures, sound and speech from the services)
#include "chat_app.h"

using namespace aichat;
namespace chatapp {

// ---- jobs -----------------------------------------------------------------------

void poll(void *);

Job make_job(Mode mode, Task task, int upto) {
  Job j;
  BackendConfig *b = backend();
  j.cfg = *b;
  j.cfg.key = load_key(j.cfg);
  j.mode = mode;
  j.task = task;
  j.params = S.chat.params;
  j.model = mode == Mode::Chat ? (S.chat.model.empty() ? b->model : S.chat.model) : current_model();
  j.media_dir = media_dir(S.chat.id.empty() ? (S.chat.id = new_id()) : S.chat.id);
  j.data_dir = fld::fld_data_dir();
  if (mode == Mode::Chat) {
    Chat upto_chat = S.chat;
    upto_chat.messages.resize(std::min((size_t)upto, upto_chat.messages.size()));
    // pictures and sounds made in the chat are not sent back
    for (auto &m : upto_chat.messages)
      if (m.role == "assistant") m.files.clear();
    int reserve = S.chat.params.max_tokens > 0 ? S.chat.params.max_tokens : 1024;
    bool raw = b->type == Type::Kobold || b->type == Type::Horde; // these trim for their own context
    j.prompt = build_prompt(upto_chat, S.has_card ? &S.card : nullptr, S.settings.persona, task,
                            raw ? 0 : S.chat.params.context, reserve);
  }
  return j;
}

void start(JobKind kind, int target, const Job &job) {
  S.run.reset(new Running);
  Running *r = S.run.get();
  r->kind = kind;
  r->target = target;
  r->model = job.model;
  Events ev;
  ev.text = [r](const std::string &s) {
    std::lock_guard<std::mutex> l(r->mu);
    r->text += s;
  };
  ev.reasoning = [r](const std::string &s) {
    std::lock_guard<std::mutex> l(r->mu);
    r->reasoning += s;
  };
  ev.status = [r](const std::string &s) {
    std::lock_guard<std::mutex> l(r->mu);
    r->status = s;
  };
  r->th = std::thread([r, job, ev] {
    Result res = generate(job, r->http, ev);
    std::lock_guard<std::mutex> l(r->mu);
    r->result = res;
    r->done = true;
    Fl::awake();
  });
  if (target >= 0) g_view->set_busy(target);
  set_status(_("Sending…"));
  update_controls();
  Fl::add_timeout(0.05, poll);
}

void finish() {
  Running *r = S.run.get();
  r->th.join();
  Result res = r->result;
  JobKind kind = r->kind;
  int t = r->target;
  bool valid = t >= 0 && t < (int)S.chat.messages.size();
  std::string status = res.note;
  if (kind == JobKind::Impersonate) {
    if (!res.ok) status = res.error;
  } else if (valid) {
    Message &m = S.chat.messages[t];
    if (kind == JobKind::Media) {
      if (res.ok) {
        m.files = res.files;
        m.text = res.text;
      } else {
        m.error = true;
        m.text = res.error;
      }
    } else if (!res.ok && m.text.empty()) {
      if (kind == JobKind::Regenerate && m.versions.size() > 1) {
        // the empty new version goes again
        m.versions.pop_back();
        m.show_version((int)m.versions.size() - 1);
        if (m.versions.size() == 1) m.versions.clear();
        status = res.error;
      } else {
        m.error = true;
        m.text = res.error;
      }
    } else {
      if (!res.ok) status = res.error;
      // the model writing the user's part, and an unfinished last sentence, are cut off
      bool clean = S.has_card || S.chat.trim_sentences;
      std::string who = S.has_card ? user_name() : "";
      if (kind == JobKind::Continue) {
        m.blocks_version = -1; // the text is not Claude's reply as it was
        if (clean) m.set_text(clean_reply(m.text, who, S.chat.trim_sentences));
      } else {
        std::string t = res.text.empty() && !res.ok ? m.text : res.text;
        bool changed = false;
        if (clean && !t.empty()) {
          std::string c = clean_reply(t, who, S.chat.trim_sentences);
          changed = !c.empty() && c != t;
          if (changed) t = c;
        }
        m.set_text(t);
        m.reasoning = res.reasoning;
        m.blocks = res.blocks;
        m.blocks_model = r->model;
        // a reply that was cut is not Claude's as it was
        m.blocks_version = res.blocks.empty() || changed ? -1 : m.current;
      }
      if (res.text.empty() && m.text.empty() && res.ok) {
        m.error = true;
        m.text = _("The reply was empty.");
      }
    }
  }
  S.run.reset();
  g_view->set_busy(-1);
  set_status(status);
  save();
  refresh_chat_list();
  update_controls();
  g_view->refresh();
  if (kind == JobKind::Impersonate) g_input->take_focus();
}

void poll(void *) {
  Running *r = S.run.get();
  if (!r) return;
  std::string text, reasoning, status;
  bool done;
  {
    std::lock_guard<std::mutex> l(r->mu);
    text.swap(r->text);
    reasoning.swap(r->reasoning);
    status.swap(r->status);
    done = r->done;
  }
  if (!status.empty()) set_status(status);
  if (!text.empty() || !reasoning.empty()) {
    if (r->kind == JobKind::Impersonate) {
      g_input_buf->append(text.c_str());
      g_input->insert_position(g_input_buf->length());
      g_input->show_insert_position();
    } else if (r->target >= 0 && r->target < (int)S.chat.messages.size()) {
      Message &m = S.chat.messages[r->target];
      if (!text.empty()) m.set_text(m.text + text);
      m.reasoning += reasoning;
      g_view->refresh_message(r->target);
    }
    if (status.empty() && !text.empty()) set_status(_("Writing…"));
  }
  if (done)
    finish();
  else
    Fl::repeat_timeout(0.05, poll);
}

void stop() {
  if (S.run) {
    S.run->http.cancel();
    set_status(_("Stopping…"));
  }
}

bool can_run() {
  BackendConfig *b = backend();
  if (!b) {
    fl_alert("%s", _("Add a service first, in Services."));
    return false;
  }
  if (!can(*b, S.chat.mode)) {
    set_status(_("This service cannot do that."));
    return false;
  }
  return true;
}

Message new_reply() {
  Message a;
  a.role = "assistant";
  a.name = S.has_card ? S.card.name : "";
  a.time = time(nullptr);
  return a;
}

std::string input_text() {
  char *t = g_input_buf->text();
  std::string s = t ? t : "";
  free(t);
  return fld::trim(s);
}

void send() {
  if (busy()) {
    stop();
    return;
  }
  if (!can_run()) return;
  std::string text = input_text();
  bool typed = !text.empty();
  std::vector<Attachment> files = S.pending;
  Mode mode = S.chat.mode;
  if (mode != Mode::Chat && text.empty()) {
    // reading the last reply aloud needs nothing typed
    if (mode == Mode::Speech)
      for (auto it = S.chat.messages.rbegin(); it != S.chat.messages.rend() && text.empty(); ++it)
        if (it->role == "assistant" && !it->error) text = it->text;
    if (text.empty()) {
      set_status(_("Write what to make first."));
      return;
    }
  }
  if (typed || !files.empty()) {
    Message u;
    u.role = "user";
    u.name = S.has_card ? user_name() : "";
    u.text = text;
    u.files = files;
    u.time = time(nullptr);
    S.chat.messages.push_back(u);
  } else if (S.chat.messages.empty()) {
    return;
  }
  S.chat.messages.push_back(new_reply());
  int target = (int)S.chat.messages.size() - 1;
  g_input_buf->text("");
  S.pending.clear();
  Job job = make_job(mode, Task::Reply, target);
  if (mode != Mode::Chat) {
    job.text = text;
    for (auto &f : files)
      if (f.kind == Kind::Image) job.inputs.push_back(f);
  }
  save();
  refresh_chat_list();
  g_view->refresh(true);
  start(mode == Mode::Chat ? JobKind::Reply : JobKind::Media, target, job);
}

int last_index() { return (int)S.chat.messages.size() - 1; }

void regenerate(int i) {
  if (busy() || i != last_index() || !can_run()) return;
  Message &m = S.chat.messages[i];
  if (m.role != "assistant") return;
  bool media = !m.files.empty() || S.chat.mode != Mode::Chat;
  if (media) {
    // the same request again: the user's message before it
    std::string text;
    std::vector<Attachment> inputs;
    for (int k = i - 1; k >= 0; k--)
      if (S.chat.messages[k].role == "user") {
        text = S.chat.messages[k].text;
        for (auto &f : S.chat.messages[k].files)
          if (f.kind == Kind::Image) inputs.push_back(f);
        break;
      }
    m.files.clear();
    m.error = false;
    m.text.clear();
    Job job = make_job(S.chat.mode, Task::Reply, i);
    job.text = text;
    job.inputs = inputs;
    start(JobKind::Media, i, job);
    return;
  }
  if (m.error) {
    m.error = false;
    m.text.clear();
    m.versions.clear();
    m.current = 0;
  } else {
    m.add_version("");
  }
  m.reasoning.clear();
  Job job = make_job(Mode::Chat, Task::Reply, i);
  start(JobKind::Regenerate, i, job);
}

void continue_reply(int i) {
  if (busy() || i != last_index() || !can_run() || S.chat.mode != Mode::Chat) return;
  if (S.chat.messages[i].role != "assistant" || S.chat.messages[i].error) return;
  Job job = make_job(Mode::Chat, Task::Continue, i + 1);
  start(JobKind::Continue, i, job);
}

void write_mine() {
  if (busy() || !can_run() || S.chat.mode != Mode::Chat) return;
  g_input_buf->text("");
  Job job = make_job(Mode::Chat, Task::Impersonate, (int)S.chat.messages.size());
  start(JobKind::Impersonate, -1, job);
}

void read_aloud(int i) {
  BackendConfig *b = backend();
  if (busy() || !b || !can(*b, Mode::Speech)) return;
  std::string text = S.chat.messages[i].text;
  S.chat.messages.push_back(new_reply());
  int target = last_index();
  Job job = make_job(Mode::Speech, Task::Reply, target);
  job.text = text;
  g_view->refresh(true);
  start(JobKind::Media, target, job);
}

} // namespace chatapp
