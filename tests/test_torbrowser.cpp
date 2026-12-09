// fl-torbrowser helpers
#include <string>

#include "test.h"
#include "tor_util.h"

int main() {
  using namespace tor;
  CHECK_EQ(arch_for("x86_64"), std::string("x86_64"));
  CHECK_EQ(arch_for("aarch64"), std::string("aarch64")); // Raspberry Pi
  CHECK_EQ(arch_for("arm64"), std::string("aarch64"));
  CHECK_EQ(arch_for("i686"), std::string("i686"));
  CHECK_EQ(arch_for("armv7l"), std::string(""));
  CHECK_EQ(arch_for("riscv64"), std::string(""));
  CHECK_EQ(download_info_url("aarch64"),
           std::string("https://aus1.torproject.org/torbrowser/update_3/release/download-linux-aarch64.json"));

  const std::string good = R"({"binary":"https://dist.torproject.org/torbrowser/16.0.4/tor-browser-linux-aarch64-16.0.4.tar.xz",)"
                           R"("git_tag":"tbb-16.0.4-build1","sig":"https://dist.torproject.org/torbrowser/16.0.4/tor-browser-linux-aarch64-16.0.4.tar.xz.asc",)"
                           R"("version":"16.0.4"})";
  Download d;
  CHECK(parse_download_info(good, d));
  CHECK_EQ(d.version, std::string("16.0.4"));
  CHECK_EQ(file_name(d.binary), std::string("tor-browser-linux-aarch64-16.0.4.tar.xz"));
  // not the Tor Project's server, plain http, mismatched signature, junk
  CHECK(!parse_download_info(R"({"binary":"https://evil.example/t.tar.xz","sig":"https://evil.example/t.tar.xz.asc","version":"1"})", d));
  CHECK(!parse_download_info(R"({"binary":"http://dist.torproject.org/t.tar.xz","sig":"http://dist.torproject.org/t.tar.xz.asc","version":"1"})", d));
  CHECK(!parse_download_info(R"({"binary":"https://dist.torproject.org/a.tar.xz","sig":"https://dist.torproject.org/b.tar.xz.asc","version":"1"})", d));
  CHECK(!parse_download_info(R"({"binary":"https://dist.torproject.org/a.tar.xz","sig":"https://dist.torproject.org/a.tar.xz.asc","version":"../x"})", d));
  CHECK(!parse_download_info("not json", d));
  CHECK_EQ(file_name("https://dist.torproject.org/x/"), std::string("tor-browser.tar.xz"));
  CHECK_EQ(file_name("https://dist.torproject.org/.."), std::string("tor-browser.tar.xz"));

  const std::string colons = "tru::1:1700000000:0:3:1:5\n"
                             "pub:-:4096:1:4E2C6E8793298290:1386021625:1801849919::-:::sc::::::23::0:\n"
                             "fpr:::::::::EF6E286DDA85EA2A4BA7DE684E2C6E8793298290:\n"
                             "sub:-:4096:1:316C1FACD62D07D9:1786400000:1858900000:::::s::::::23:\n"
                             "fpr:::::::::022DA248432D2A0E0F54E65E316C1FACD62D07D9:\n";
  CHECK(primary_fingerprint_is(colons, kSigningKey));
  CHECK(!primary_fingerprint_is(colons, "022DA248432D2A0E0F54E65E316C1FACD62D07D9"));
  CHECK(!primary_fingerprint_is("", kSigningKey));
  return test_result("torbrowser");
}
