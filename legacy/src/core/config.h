#pragma once
#include <map>
#include <string>

namespace dmu {

// Простий файл налаштувань "ключ=значення" (UTF-8, коментарі з '#').
class Config {
 public:
  void Parse(const std::string& text);
  std::string Serialize() const;
  std::string Get(const std::string& key, const std::string& def) const;
  bool GetBool(const std::string& key, bool def) const;
  int GetInt(const std::string& key, int def) const;
  void Set(const std::string& key, const std::string& value);
  void SetBool(const std::string& key, bool v) { Set(key, v ? "1" : "0"); }

 private:
  std::map<std::string, std::string> values_;
};

}  // namespace dmu
