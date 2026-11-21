#pragma once

#include <QList>
#include <QPair>
#include <QString>
#include <optional>

// Ядро AI-асистента (порт core/Assistant.kt): промпти, нейтралізація недовіреного тексту,
// розбір SSE, повідомлення про помилки. Без мережі й UI — повністю тестується.
namespace dmu::ai {

enum class Mode { Summary, KeyFacts, Notes, Explain, Ask };

QString modeLabel(Mode mode);

struct Message {
    QString role;     // "user" або "assistant"
    QString content;
    bool operator==(const Message &o) const { return role == o.role && content == o.content; }
};

// Зміст сторінки. Це недовірені дані.
struct Page {
    QString title;
    QString url;
    QString text;
    QString selection;
};

namespace models {
inline constexpr const char *Default = "claude-haiku-5-5";
// (ідентифікатор, підпис)
QList<QPair<QString, QString>> choices();
QString normalize(const QString &id);
} // namespace models

namespace key {
QString normalize(const QString &raw);
bool looksValid(const QString &raw);
// "sk-ant-…WXYZ": ключ ніколи не показується повністю.
QString mask(const QString &key);
} // namespace key

namespace prompts {
inline constexpr int MaxPageChars = 60000;
inline constexpr int MaxSelectionChars = 12000;
inline constexpr int MaxQuestionChars = 2000;
inline constexpr int MaxHistoryChars = 90000;
inline constexpr int MaxTokens = 2048;
inline constexpr const char *ApiVersion = "2023-06-01";

QString system();
// Залишає початок і кінець тексту, якщо він задовгий.
QString trim(const QString &text, int max);
// Екранує службові теги, щоб текст сторінки не міг «вийти» з контейнера.
QString neutralize(const QString &text);
QString task(Mode mode, const QString &question);
QString pageBlock(const Page &page);
Message firstMessage(Mode mode, const Page &page, const QString &question);
Message followUp(const QString &question);
// Перше повідомлення лишається, найстаріші пари відкидаються; ролі чергуються.
QList<Message> trimHistory(const QList<Message> &history, int maxChars = MaxHistoryChars);
QByteArray requestJson(const QString &model, const QList<Message> &history);
} // namespace prompts

// Розбір потоку server-sent events від API повідомлень.
class SseParser {
public:
    struct Event {
        enum class Kind { Text, Stop, Failure } kind;
        QString value; // текст, причина зупинки або повідомлення про помилку
    };
    // Приймає один рядок потоку; повертає подію або nullopt (службові рядки, ping, порожні).
    std::optional<Event> feed(const QString &line) const;
};

namespace errors {
// Зрозуміле повідомлення за HTTP-кодом і тілом помилки API.
QString fromBody(const QByteArray &body, int httpCode);
} // namespace errors

// Не частіше ніж раз на MinIntervalMs: випадкові подвійні натискання не спалюють квоту.
namespace throttle {
inline constexpr qint64 MinIntervalMs = 1000;
bool allowed(qint64 lastMs, qint64 nowMs);
} // namespace throttle

} // namespace dmu::ai
