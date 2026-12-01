#include "core/entry_list.h"
#include "core/text_utils.h"
#include <cstdio>
#include <cstdlib>

namespace dmu {
namespace {
std::string CleanField(std::string s) {
  for (size_t i = 0; i < s.size(); ++i)
    if (s[i] == '\t' || s[i] == '\r' || s[i] == '\n') s[i] = ' ';
  return s;
}
}  // namespace

void EntryList::Parse(const std::string& text) {
  items_.clear();
  std::vector<std::string> lines = SplitLines(text);
  for (size_t i = 0; i < lines.size(); ++i) {
    const std::string& l = lines[i];
    size_t t1 = l.find('\t');
    if (t1 == std::string::npos) continue;
    size_t t2 = l.find('\t', t1 + 1);
    if (t2 == std::string::npos) continue;
    Entry e;
    e.time = strtoll(l.substr(0, t1).c_str(), NULL, 10);
    e.title = l.substr(t1 + 1, t2 - t1 - 1);
    e.url = l.substr(t2 + 1);
    if (!e.url.empty()) items_.push_back(e);
  }
}

std::string EntryList::Serialize() const {
  std::string o;
  char buf[32];
  for (size_t i = 0; i < items_.size(); ++i) {
    snprintf(buf, sizeof(buf), "%lld", items_[i].time);
    o += buf;
    o += '\t';
    o += CleanField(items_[i].title);
    o += '\t';
    o += CleanField(items_[i].url);
    o += '\n';
  }
  return o;
}

void EntryList::Add(const std::string& title, const std::string& url, long long time, size_t maxEntries) {
  if (url.empty()) return;
  for (size_t i = 0; i < items_.size(); ++i) {
    if (items_[i].url == url) {
      items_.erase(items_.begin() + static_cast<long>(i));
      break;
    }
  }
  Entry e;
  e.title = title.empty() ? url : title;
  e.url = url;
  e.time = time;
  items_.insert(items_.begin(), e);
  if (maxEntries > 0 && items_.size() > maxEntries) items_.resize(maxEntries);
}

bool EntryList::Remove(const std::string& url) {
  for (size_t i = 0; i < items_.size(); ++i) {
    if (items_[i].url == url) {
      items_.erase(items_.begin() + static_cast<long>(i));
      return true;
    }
  }
  return false;
}

bool EntryList::Contains(const std::string& url) const {
  for (size_t i = 0; i < items_.size(); ++i)
    if (items_[i].url == url) return true;
  return false;
}

std::string SerializeSession(const std::vector<std::string>& urls, int active) {
  char buf[16];
  snprintf(buf, sizeof(buf), "%d\n", active);
  std::string o = buf;
  for (size_t i = 0; i < urls.size(); ++i) o += CleanField(urls[i]) + "\n";
  return o;
}

bool ParseSession(const std::string& text, std::vector<std::string>* urls, int* active) {
  std::vector<std::string> lines = SplitLines(text);
  urls->clear();
  *active = 0;
  if (lines.empty()) return false;
  *active = atoi(lines[0].c_str());
  for (size_t i = 1; i < lines.size(); ++i)
    if (!Trim(lines[i]).empty()) urls->push_back(Trim(lines[i]));
  if (*active < 0 || *active >= static_cast<int>(urls->size())) *active = 0;
  return !urls->empty();
}

}  // namespace dmu
