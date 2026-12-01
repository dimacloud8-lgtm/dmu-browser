#include "core/blocklist.h"
#include "core/text_utils.h"

namespace dmu {
namespace {

bool ValidHost(const std::string& h) {
  if (h.size() < 3 || h.size() > 253 || h.find('.') == std::string::npos) return false;
  if (h[0] == '.' || h[h.size() - 1] == '.') return false;
  for (size_t i = 0; i < h.size(); ++i) {
    char c = h[i];
    bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_';
    if (!ok) return false;
  }
  return true;
}

// Наближення «зареєстрованого домену»: останні 2 мітки (3 — для поширених двомітних суфіксів).
std::string BaseDomain(const std::string& host) {
  static const char* kSld[] = {"com.ua", "org.ua", "net.ua", "in.ua", "kiev.ua", "lviv.ua", "co.uk", "org.uk",
                               "com.au", "co.jp", "com.br", "co.in", "com.cn", "com.tr", "co.za", "com.pl"};
  size_t last = host.rfind('.');
  if (last == std::string::npos) return host;
  size_t prev = host.rfind('.', last - 1);
  if (prev == std::string::npos) return host;
  std::string two = host.substr(prev + 1);
  for (size_t i = 0; i < sizeof(kSld) / sizeof(kSld[0]); ++i) {
    if (two == kSld[i]) {
      size_t p3 = prev == 0 ? std::string::npos : host.rfind('.', prev - 1);
      return p3 == std::string::npos ? host : host.substr(p3 + 1);
    }
  }
  return two;
}

}  // namespace

void Blocklist::Clear() {
  any_.clear();
  thirdParty_.clear();
}

void Blocklist::AddHost(const std::string& host, bool thirdPartyOnly) {
  std::string h = ToLowerAscii(host);
  if (!ValidHost(h)) return;
  (thirdPartyOnly ? thirdParty_ : any_).insert(h);
}

int Blocklist::AddList(const std::string& text) {
  int added = 0;
  std::vector<std::string> lines = SplitLines(text);
  for (size_t i = 0; i < lines.size(); ++i) {
    std::string line = Trim(lines[i]);
    if (line.empty() || line[0] == '!' || line[0] == '#' || line[0] == '[') continue;
    if (StartsWith(line, "@@")) continue;

    if (StartsWith(line, "||")) {
      std::string rule = line.substr(2);
      bool third = false;
      size_t dollar = rule.find('$');
      if (dollar != std::string::npos) {
        std::string opts = rule.substr(dollar + 1);
        rule.erase(dollar);
        if (opts != "third-party" && opts != "3p") continue;  // інші опції не підтримуються
        third = true;
      }
      if (rule.empty() || rule[rule.size() - 1] != '^') continue;
      rule.erase(rule.size() - 1);
      if (rule.find_first_of("/*^|?") != std::string::npos) continue;  // лише чисті домени
      size_t before = size();
      AddHost(rule, third);
      if (size() > before) ++added;
      continue;
    }

    // формат hosts: "0.0.0.0 domain" / "127.0.0.1 domain" / просто "domain"
    std::string host;
    size_t sp = line.find_first_of(" \t");
    if (sp != std::string::npos) {
      std::string ip = line.substr(0, sp);
      if (ip != "0.0.0.0" && ip != "127.0.0.1") continue;
      host = Trim(line.substr(sp + 1));
      size_t hash = host.find('#');
      if (hash != std::string::npos) host = Trim(host.substr(0, hash));
      if (host.find_first_of(" \t") != std::string::npos) continue;
    } else {
      host = line;
    }
    if (host == "localhost" || host == "local" || host == "broadcasthost") continue;
    size_t before = size();
    AddHost(host, false);
    if (size() > before) ++added;
  }
  return added;
}

bool Blocklist::SameSite(const std::string& host, const std::string& ruleHost) {
  return BaseDomain(host) == BaseDomain(ruleHost);
}

bool Blocklist::ShouldBlock(const std::string& requestHost, const std::string& pageHost) const {
  if (requestHost.empty()) return false;
  if (!pageHost.empty() && BaseDomain(requestHost) == BaseDomain(pageHost)) return false;  // власний сайт
  std::string h = requestHost;
  while (true) {
    if (any_.count(h)) return true;
    if (thirdParty_.count(h) && !(!pageHost.empty() && SameSite(pageHost, h))) return true;
    size_t dot = h.find('.');
    if (dot == std::string::npos) break;
    h.erase(0, dot + 1);
    if (h.find('.') == std::string::npos) break;  // не перевіряємо голі TLD
  }
  return false;
}

const char* Blocklist::BuiltinList() {
  return
      "doubleclick.net\n googleadservices.com\n googlesyndication.com\n adservice.google.com\n"
      "google-analytics.com\n googletagmanager.com\n googletagservices.com\n 2mdn.net\n"
      "adnxs.com\n adsrvr.org\n advertising.com\n criteo.com\n criteo.net\n outbrain.com\n taboola.com\n"
      "scorecardresearch.com\n quantserve.com\n moatads.com\n openx.net\n pubmatic.com\n rubiconproject.com\n"
      "casalemedia.com\n amazon-adsystem.com\n adform.net\n smartadserver.com\n yieldmo.com\n"
      "mc.yandex.ru\n an.yandex.ru\n ads.yahoo.com\n analytics.yahoo.com\n bat.bing.com\n"
      "facebook.net\n connect.facebook.net\n hotjar.com\n mouseflow.com\n mixpanel.com\n segment.io\n"
      "adsafeprotected.com\n serving-sys.com\n zedo.com\n revcontent.com\n mgid.com\n popads.net\n"
      "propellerads.com\n exoclick.com\n adcolony.com\n appsflyer.com\n branch.io\n";
}

}  // namespace dmu
