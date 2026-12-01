#include "core/url_utils.h"
#include "core/text_utils.h"

namespace dmu {
namespace {

bool IsAlpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool IsDigit(char c) { return c >= '0' && c <= '9'; }

bool KnownScheme(const std::string& lower) {
  static const char* kSchemes[] = {"http://", "https://", "file://", "about:", "view-source:", "chrome://"};
  for (size_t i = 0; i < sizeof(kSchemes) / sizeof(kSchemes[0]); ++i)
    if (StartsWith(lower, kSchemes[i])) return true;
  return false;
}

std::string HostPart(const std::string& t) {
  size_t e = t.find_first_of("/?#");
  return e == std::string::npos ? t : t.substr(0, e);
}

bool HasPort(const std::string& hostPort) {
  if (!hostPort.empty() && hostPort[0] == '[') {
    size_t rb = hostPort.find(']');
    return rb != std::string::npos && rb + 1 < hostPort.size() && hostPort[rb + 1] == ':';
  }
  size_t c = hostPort.rfind(':');
  if (c == std::string::npos || c + 1 >= hostPort.size()) return false;
  for (size_t i = c + 1; i < hostPort.size(); ++i)
    if (!IsDigit(hostPort[i])) return false;
  return true;
}

std::string StripPort(const std::string& hostPort) {
  if (!HasPort(hostPort)) return hostPort;
  return hostPort.substr(0, hostPort.rfind(':'));
}

bool IsIPv4(const std::string& h) {
  int parts = 0, digits = 0;
  for (size_t i = 0; i < h.size(); ++i) {
    if (IsDigit(h[i])) {
      if (++digits > 3) return false;
    } else if (h[i] == '.') {
      if (digits == 0) return false;
      ++parts;
      digits = 0;
    } else {
      return false;
    }
  }
  return digits > 0 && parts == 3;
}

bool LooksLikeHost(const std::string& t) {
  std::string hp = HostPart(t);
  if (hp.empty()) return false;
  if (hp[0] == '[') return hp.find(']') != std::string::npos;
  std::string h = StripPort(hp);
  if (h.empty()) return false;
  if (ToLowerAscii(h) == "localhost") return true;
  if (IsIPv4(h)) return true;
  if (h[0] == '.' || h[h.size() - 1] == '.' || h.find("..") != std::string::npos) return false;
  if (h.find('.') == std::string::npos) return false;
  for (size_t i = 0; i < h.size(); ++i) {
    unsigned char c = static_cast<unsigned char>(h[i]);
    bool ok = IsAlpha(h[i]) || IsDigit(h[i]) || h[i] == '-' || h[i] == '.' || h[i] == '_' || h[i] == '~' ||
              h[i] == '%' || c >= 0x80;
    if (!ok) return false;
  }
  return true;
}

std::string EncodePathMinimal(const std::string& p) {
  std::string o;
  for (size_t i = 0; i < p.size(); ++i) {
    char c = p[i];
    if (c == '\\') o += '/';
    else if (c == ' ') o += "%20";
    else if (c == '#') o += "%23";
    else if (c == '%') o += "%25";
    else o += c;
  }
  return o;
}

}  // namespace

std::string PercentEncode(const std::string& s) {
  static const char* kHex = "0123456789ABCDEF";
  std::string o;
  for (size_t i = 0; i < s.size(); ++i) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (IsAlpha(s[i]) || IsDigit(s[i]) || c == '-' || c == '.' || c == '_' || c == '~') {
      o += s[i];
    } else if (c == ' ') {
      o += '+';
    } else {
      o += '%';
      o += kHex[c >> 4];
      o += kHex[c & 15];
    }
  }
  return o;
}

std::string HostOf(const std::string& url) {
  size_t p = url.find("://");
  if (p == std::string::npos) return std::string();
  size_t start = p + 3;
  size_t end = url.find_first_of("/?#", start);
  std::string auth = url.substr(start, end == std::string::npos ? std::string::npos : end - start);
  size_t at = auth.rfind('@');
  if (at != std::string::npos) auth.erase(0, at + 1);
  return ToLowerAscii(StripPort(auth));
}

std::string StripCredentials(const std::string& url) {
  size_t p = url.find("://");
  if (p == std::string::npos) return url;
  size_t start = p + 3;
  size_t end = url.find_first_of("/?#", start);
  size_t at = url.find('@', start);
  if (at == std::string::npos || (end != std::string::npos && at > end)) return url;
  return url.substr(0, start) + url.substr(at + 1);
}

bool IsHistoryUrl(const std::string& url) {
  std::string l = ToLowerAscii(url.substr(0, 8));
  return StartsWith(l, "http://") || StartsWith(l, "https://");
}

std::string NormalizeInput(const std::string& input, const std::string& searchTemplate,
                           const std::string& defaultScheme) {
  std::string t = Trim(input);
  if (t.empty()) return std::string();
  std::string lower = ToLowerAscii(t);
  if (StartsWith(lower, "javascript:") || StartsWith(lower, "vbscript:")) return std::string();
  if (KnownScheme(lower)) return t;
  if (t.size() >= 3 && IsAlpha(t[0]) && t[1] == ':' && (t[2] == '\\' || t[2] == '/'))
    return "file:///" + EncodePathMinimal(t);
  if (StartsWith(t, "\\\\")) return "file://" + EncodePathMinimal(t.substr(2));
  if (t.find_first_of(" \t") == std::string::npos && LooksLikeHost(t)) {
    std::string hp = HostPart(t);
    std::string h = StripPort(hp);
    bool plain = ToLowerAscii(h) == "localhost" || IsIPv4(h) || (!hp.empty() && hp[0] == '[') || HasPort(hp);
    return std::string(plain ? "http" : (defaultScheme == "http" ? "http" : "https")) + "://" + t;
  }
  return ReplaceAll(searchTemplate, "%s", PercentEncode(t));
}

}  // namespace dmu
