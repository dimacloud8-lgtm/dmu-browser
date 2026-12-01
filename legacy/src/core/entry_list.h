#pragma once
#include <string>
#include <vector>

namespace dmu {

struct Entry {
  std::string title;  // UTF-8
  std::string url;    // UTF-8
  long long time;     // Unix-час (с); 0 — невідомо
};

// Список «заголовок + адреса» для закладок та історії. Формат файлу: "time\ttitle\turl\n".
class EntryList {
 public:
  void Parse(const std::string& text);
  std::string Serialize() const;
  // Додає запис на початок; для історії (moveToFront) наявний запис з тією ж адресою переноситься вперед.
  void Add(const std::string& title, const std::string& url, long long time, size_t maxEntries);
  bool Remove(const std::string& url);
  bool Contains(const std::string& url) const;
  void Clear() { items_.clear(); }
  size_t size() const { return items_.size(); }
  const Entry& at(size_t i) const { return items_[i]; }

 private:
  std::vector<Entry> items_;
};

// Сесія: перший рядок — індекс активної вкладки, далі адреси.
std::string SerializeSession(const std::vector<std::string>& urls, int active);
bool ParseSession(const std::string& text, std::vector<std::string>* urls, int* active);

}  // namespace dmu
