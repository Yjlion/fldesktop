// firewalld helpers: port parsing, texts; with FLD_FW_MOCK (set by
// firewall-mock.sh) the client against a mock firewalld that answers
// ("allow") or refuses every read ("deny")
#include <FL/Fl.H>

#include <cstdlib>
#include <cstring>
#include <functional>

#include "fwclient.h"
#include "test.h"

static bool wait_for(std::function<bool()> cond, double secs = 5) {
  for (double t = 0; t < secs; t += 0.02) {
    if (cond()) return true;
    Fl::wait(0.02);
  }
  return cond();
}

int main() {
  std::string port, proto;
  CHECK(fw::parse_port("8080/tcp", port, proto));
  CHECK_EQ(port, std::string("8080"));
  CHECK_EQ(proto, std::string("tcp"));
  CHECK(fw::parse_port(" 27000-27100/UDP ", port, proto));
  CHECK_EQ(port, std::string("27000-27100"));
  CHECK_EQ(proto, std::string("udp"));
  CHECK(fw::parse_port("443", port, proto));
  CHECK_EQ(proto, std::string("tcp"));
  CHECK(!fw::parse_port("0/tcp", port, proto));
  CHECK(!fw::parse_port("70000/tcp", port, proto));
  CHECK(!fw::parse_port("100-50/tcp", port, proto));
  CHECK(!fw::parse_port("http/tcp", port, proto));
  CHECK(!fw::parse_port("80/icmp", port, proto));
  fw::ForwardPort f{"8080", "tcp", "80", "192.168.1.5"};
  CHECK_EQ(f.text(), std::string("8080/tcp → 192.168.1.5:80"));
  fw::ForwardPort g{"2222", "tcp", "22", ""};
  CHECK_EQ(g.text(), std::string("2222/tcp → port 22"));
  CHECK_EQ(fw::error_text("INVALID_PORT: 99999"), std::string("The port is not valid."));
  CHECK_EQ(fw::error_text("org.freedesktop.DBus.Error.ServiceUnknown"),
           std::string("The firewall service (firewalld) is not running."));
  CHECK_EQ(fw::target_text("ACCEPT"), std::string("Accept all incoming connections"));
  fw::State st;
  fw::Zone z;
  z.name = "home";
  st.zones.push_back(z);
  CHECK(st.zone("home") != nullptr);
  CHECK(st.zone("work") == nullptr);
  CHECK(st.status == fw::Status::Connecting); // not "not running" before anything is known
  CHECK(fw::is_denied("org.fedoraproject.FirewallD1.NotAuthorizedException: x"));
  CHECK(fw::is_denied("org.freedesktop.DBus.Error.AccessDenied"));
  CHECK(!fw::is_denied("INVALID_ZONE"));

  if (const char *mode = getenv("FLD_FW_MOCK")) {
    bool deny = !strcmp(mode, "deny");
    Fl::lock();
    fw::Client &c = fw::Client::get();
    bool saw_not_running = false;
    c.on_changed = [&] { saw_not_running |= c.state().status == fw::Status::NotRunning; };
    c.start();
    if (deny) {
      CHECK(wait_for([&] { return c.state().status == fw::Status::NotAuthorized; }));
      CHECK(!c.state().running);
      CHECK(c.state().zones.empty());
      CHECK_EQ(c.state().version, std::string("2.3.0"));
    } else {
      CHECK(wait_for([&] { return c.state().status == fw::Status::Running && !c.state().zones.empty(); }));
      CHECK(c.state().running);
      CHECK_EQ(c.state().default_zone, std::string("public"));
      CHECK_EQ(c.state().zones.size(), (size_t)2);
      CHECK(c.state().service("ssh") != nullptr);
    }
    CHECK(!saw_not_running);
  }
  return test_result("firewall");
}
