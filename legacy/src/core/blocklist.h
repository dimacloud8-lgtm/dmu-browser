#pragma once
#include <string>
#include <unordered_set>

namespace dmu {

// Доменний блокувальник реклами/трекерів. Після завантаження списків об'єкт лише читається
// (безпечно викликати ShouldBlock з потоку мережі).
// Підтримує: формат hosts ("0.0.0.0 domain"), ABP "||domain^" (опції — лише $third-party), прості домени.
class Blocklist {
 public:
  void AddHost(const std::string& host, bool thirdPartyOnly = false);
  // Повертає кількість доданих правил.
  int AddList(const std::string& text);
  bool ShouldBlock(const std::string& requestHost, const std::string& pageHost) const;
  size_t size() const { return any_.size() + thirdParty_.size(); }
  void Clear();

  static const char* BuiltinList();

 private:
  static bool SameSite(const std::string& host, const std::string& ruleHost);
  std::unordered_set<std::string> any_;
  std::unordered_set<std::string> thirdParty_;
};

}  // namespace dmu
