#pragma once

#include "core/assistant.h"
#include "net/ai_client.h"
#include "security/ai_key_store.h"

#include <QDialog>
#include <QPointer>
#include <QUrl>
#include <QVariant>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

namespace dmu {

class BrowserTab;

// AI-асистент (порт екрана Android): підсумок, факти, конспект, пояснення виділеного, запитання з продовженням.
// Працює з власним ключем користувача (DPAPI), потребує явної згоди, не має інструментів і не діє на сторінці.
class AssistantDialog final : public QDialog
{
    Q_OBJECT
public:
    // readOnlyProfile: приватне вікно — ключ не змінюється, а згода/модель діють лише до закриття вікна.
    AssistantDialog(const QString &keyPath, bool readOnlyProfile, QWidget *parent = nullptr);
    ~AssistantDialog() override;

    void setModel(const QString &model);
    void setConsent(bool consent) { consent_ = consent; }
    // Показує діалог для вкладки; для іншої адреси попередня розмова скидається.
    void showFor(BrowserTab *tab);

signals:
    void modelChanged(const QString &model);
    void consentChanged(bool consent);

private:
    void ask(ai::Mode mode, const QString &question);
    void onCollected(const QPointer<BrowserTab> &guard, const QUrl &requestedUrl, ai::Mode mode, const QString &question,
                     const QVariant &value);
    void beginRequest(ai::Mode mode, const QString &question, const ai::Page &page);
    void sendRequest(const QString &heading);
    void finish(bool ok, const QString &message, bool truncated);
    void stopRequest();
    bool ensureReady();
    void openKeyDialog();
    void setBusy(bool busy);
    void setStatus(const QString &text, bool error = false);
    void resetConversation();

    ai::KeyStore keyStore_;
    ai::Client client_;
    bool readOnlyProfile_;
    QString model_;
    bool consent_{false};

    QPointer<BrowserTab> tab_;
    QUrl pageUrl_;
    QList<ai::Message> history_;
    QString answer_;
    qint64 lastRequestMs_{0};
    bool busy_{false};

    QLabel *pageLabel_{};
    QLabel *status_{};
    QPlainTextEdit *output_{};
    QLineEdit *question_{};
    QPushButton *summary_{};
    QPushButton *facts_{};
    QPushButton *notes_{};
    QPushButton *explain_{};
    QPushButton *send_{};
    QPushButton *stop_{};
};

} // namespace dmu
