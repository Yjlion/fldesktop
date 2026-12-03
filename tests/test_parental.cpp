// malcontent over D-Bus against the mock of parental-mock.sh
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "fld/parental.h"
#include "test.h"

using namespace fld::parental;

int main() {
  const char *mode = getenv("FLD_MCT_MOCK");
  if (!mode) {
    printf("run through parental-mock.sh\n");
    return 77;
  }
  AppFilter f;
  SessionLimits l;
  std::string err;
  Status s = load(1500, f, l, err);
  if (!strcmp(mode, "deny")) {
    CHECK(s == Status::NotAuthorized);
    CHECK(save(1500, f, l, err) == Status::NotAuthorized);
  } else {
    CHECK(s == Status::Ok);
    CHECK(!f.allowlist);
    CHECK_EQ(f.apps.size(), (size_t)2);
    CHECK_EQ(f.apps[0], std::string("app/org.example.Game/x86_64/stable"));
    CHECK_EQ(f.oars["violence-bloodshed"], std::string("mild"));
    CHECK(f.user_install && !f.system_install);
    CHECK(l.daily && l.start == 28800 && l.end == 72000);
    // change everything and read it back
    f.apps = {"/usr/bin/sh"};
    f.oars = oars_for_age(12);
    f.user_install = false;
    f.system_install = true;
    l.daily = false;
    l.start = 3600;
    l.end = 7200;
    CHECK(save(1500, f, l, err) == Status::Ok);
    AppFilter g;
    SessionLimits m;
    CHECK(load(1500, g, m, err) == Status::Ok);
    CHECK_EQ(g.apps.size(), (size_t)1);
    CHECK(g.oars == oars_for_age(12));
    CHECK(!g.user_install && g.system_install);
    CHECK(!m.daily && m.start == 3600 && m.end == 7200);
    // the current user (not in the mock: FindUserById answers for any uid)
    CHECK_EQ(current_user_filter().apps.size(), (size_t)1);
  }
  return test_result("parental");
}
