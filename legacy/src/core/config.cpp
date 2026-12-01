#include "core/config.h"
#include "core/text_utils.h"
#include <cstdlib>

namespace dmu {

void Config::Parse(const std::string& text) {
  std::string t = text;
  if (t.size() >= 3 && static_cast<unsigned char>(t[0]) == 0xEF && static_cast<unsigned char>(t[1]) == 0xBB &&
      static_cast<unsigned char>(t[2]) == 0xBF)
    t.erase(0, 3);
  std::vector<std::string> lines = SplitLines(t);
  for (size_t i = 0; i < lines.size(); ++i) {
    std::string l = Trim(lines[i]);
    if (l.empty() || l[0] == '#' || l[0] == ';') continue;
    size_t eq = l.find('=');
    if (eq == std::string::npos) continue;
    std::string k = Trim(l.substr(0, eq));
    if (!k.empty()) values_[k] = Trim(l.substr(eq + 1));
  }
}

std::string Config::Serialize() const {
  std::string o = "# DMU Legacy — налаштування (редагуйте при закритому браузері)\n";
  for (std::map<std::string, std::string>::const_iterator it = values_.begin(); it != values_.end(); ++it)
    o += it->first + "=" + it->second + "\n";
  return o;
}

std::string Config::Get(const std::string& key, const std::string& def) const {
  std::map<std::string, std::string>::const_iterator it = values_.find(key);
  return it == values_.end() ? def : it->second;
}

bool Config::GetBool(const std::string& key, bool def) const {
  std::string v = ToLowerAscii(Get(key, def ? "1" : "0"));
  return v == "1" || v == "true" || v == "yes" || v == "on";
}

int Config::GetInt(const std::string& key, int def) const {
  std::string v = Get(key, "");
  if (v.empty()) return def;
  char* end = NULL;
  long n = strtol(v.c_str(), &end, 10);
  return (end && *end == '\0') ? static_cast<int>(n) : def;
}

void Config::Set(const std::string& key, const std::string& value) { values_[key] = value; }

}  // namespace dmu
