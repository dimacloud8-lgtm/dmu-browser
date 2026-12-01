#include <cstdio>
#include <string>
#include "core/blocklist.h"
#include "core/config.h"
#include "core/entry_list.h"
#include "core/start_page.h"
#include "core/text_utils.h"
#include "core/url_utils.h"

static int g_fail = 0;
#define CHECK_EQ(a, b)                                                                                 \
  do {                                                                                                 \
    std::string _a = (a), _b = (b);                                                                    \
    if (_a != _b) { ++g_fail; printf("FAIL %s:%d\n  got:      %s\n  expected: %s\n", __FILE__, __LINE__, _a.c_str(), _b.c_str()); } \
  } while (0)
#define CHECK(c) do { if (!(c)) { ++g_fail; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace dmu;

int main() {
  const std::string S = "https://www.google.com/search?q=%s";
  CHECK_EQ(NormalizeInput("  example.com ", S, "https"), "https://example.com");
  CHECK_EQ(NormalizeInput("example.com/a b", S, "https"), "https://www.google.com/search?q=example.com%2Fa+b");
  CHECK_EQ(NormalizeInput("localhost:8080/x", S, "https"), "http://localhost:8080/x");
  CHECK_EQ(NormalizeInput("192.168.0.1", S, "https"), "http://192.168.0.1");
  CHECK_EQ(NormalizeInput("http://a.b/c", S, "https"), "http://a.b/c");
  CHECK_EQ(NormalizeInput("HTTPS://A.B", S, "https"), "HTTPS://A.B");
  CHECK_EQ(NormalizeInput("javascript:alert(1)", S, "https"), "");
  CHECK_EQ(NormalizeInput("", S, "https"), "");
  CHECK_EQ(NormalizeInput("привіт світ", S, "https"),
           "https://www.google.com/search?q=%D0%BF%D1%80%D0%B8%D0%B2%D1%96%D1%82+%D1%81%D0%B2%D1%96%D1%82");
  CHECK_EQ(NormalizeInput("C:\\Docs\\my file.html", S, "https"), "file:///C:/Docs/my%20file.html");
  CHECK_EQ(NormalizeInput("\\\\srv\\share\\a.txt", S, "https"), "file://srv/share/a.txt");
  CHECK_EQ(NormalizeInput("cats", S, "https"), "https://www.google.com/search?q=cats");
  CHECK_EQ(NormalizeInput("a.com", S, "http"), "http://a.com");
  CHECK_EQ(NormalizeInput("[::1]:80", S, "https"), "http://[::1]:80");

  CHECK_EQ(HostOf("https://User:pw@WWW.Example.com:8443/p?q#f"), "www.example.com");
  CHECK_EQ(HostOf("file:///C:/x"), "");
  CHECK_EQ(HostOf("about:blank"), "");
  CHECK_EQ(StripCredentials("https://u:p@h.com/x@y"), "https://h.com/x@y");
  CHECK_EQ(StripCredentials("https://h.com/x@y"), "https://h.com/x@y");
  CHECK(IsHistoryUrl("https://a.b"));
  CHECK(!IsHistoryUrl("file:///a"));

  Blocklist b;
  b.AddList("! comment\n0.0.0.0 ads.example.com # x\n127.0.0.1 localhost\n||tracker.net^\n||cdn.thing.com^$third-party\n"
            "||bad.com/path^\n@@||ok.com^\nplain-domain.org\n||x.com^$script\n");
  CHECK(b.size() == 4);
  CHECK(b.ShouldBlock("ads.example.com", "site.com"));
  CHECK(b.ShouldBlock("sub.tracker.net", "site.com"));
  CHECK(!b.ShouldBlock("tracker.net", "tracker.net"));          // власний сайт
  CHECK(!b.ShouldBlock("img.tracker.net", "www.tracker.net"));  // піддомен власного сайту
  CHECK(b.ShouldBlock("cdn.thing.com", "site.com"));
  CHECK(!b.ShouldBlock("cdn.thing.com", "thing.com"));
  CHECK(!b.ShouldBlock("example.com", "site.com"));
  CHECK(!b.ShouldBlock("bad.com", "site.com"));
  Blocklist d;
  CHECK(d.AddList(Blocklist::BuiltinList()) > 40);
  CHECK(d.ShouldBlock("pagead2.googlesyndication.com", "news.ua"));

  EntryList e;
  e.Add("A\tB", "http://a", 100, 3);
  e.Add("", "http://b", 101, 3);
  e.Add("C", "http://a", 102, 3);
  e.Add("D", "http://d", 103, 3);
  e.Add("E", "http://e", 104, 3);
  CHECK(e.size() == 3);
  CHECK_EQ(e.at(0).url, "http://e");
  CHECK(!e.Contains("http://b"));
  EntryList e2;
  e2.Parse(e.Serialize());
  CHECK(e2.size() == 3 && e2.at(2).url == "http://a" && e2.at(0).time == 104);
  CHECK(e2.Remove("http://a") && !e2.Contains("http://a"));

  std::vector<std::string> u; int act = -1;
  std::vector<std::string> in; in.push_back("http://a"); in.push_back("http://b");
  CHECK(ParseSession(SerializeSession(in, 1), &u, &act) && u.size() == 2 && act == 1);
  CHECK(!ParseSession("", &u, &act));
  CHECK(ParseSession("9\nhttp://z\n", &u, &act) && act == 0);

  Config c;
  c.Parse("\xEF\xBB\xBF# x\nhomepage = start\nadblock=0\nzoom=abc\nn=7\n");
  CHECK_EQ(c.Get("homepage", ""), "start");
  CHECK(!c.GetBool("adblock", true));
  CHECK(c.GetInt("zoom", 5) == 5 && c.GetInt("n", 0) == 7);
  Config c2; c2.Parse(c.Serialize());
  CHECK_EQ(c2.Get("n", ""), "7");

  CHECK_EQ(TruncateUtf8("привіт світ", 6), "привіт...");
  CHECK_EQ(TruncateUtf8("abc", 6), "abc");
  CHECK_EQ(EscapeHtml("<a href=\"x\">&"), "&lt;a href=&quot;x&quot;&gt;&amp;");
  CHECK(BuildStartPage(e, S, "note <b>").find("note &lt;b&gt;") != std::string::npos);
  CHECK(BuildErrorPage("http://x/<", "err", -202).find("Install-Roots") != std::string::npos);

  printf(g_fail ? "FAILED: %d\n" : "OK\n", g_fail);
  return g_fail ? 1 : 0;
}
