#pragma once

#include "policy.h"

#include <QString>
#include <QStringList>

namespace dmu {

struct Settings {
    QString homepage;  // empty => built-in start page
    QString searchEngine{QStringLiteral("https://www.google.com.ua/search?q={query}")};
    bool httpsOnly{true};
    QStringList httpsExceptions;  // hosts that may stay on plain HTTP
    bool sendGpc{true};           // Sec-GPC + DNT
    bool blockTrackers{true};
    bool blockThirdPartyCookies{true};
    bool restoreSession{true};
    bool askDownloadLocation{false};
    bool advancedDownloads{true};  // власний менеджер: частини, черга, ліміт, сортування (не діє в Tor-вікнах)
    int downloadParts{4};          // 1..8 паралельних частин одного файлу
    int downloadConcurrent{3};     // 1..5 файлів одночасно
    int downloadLimitKbps{0};      // 0 = без обмеження, до 100000 КБ/с
    bool downloadAutoSort{true};   // розкладати файли за типом у Завантаження/DMU/<категорія>
    int speechRate{100};           // озвучення: швидкість 50..300 %
    int speechPitch{100};          // висота 50..200 %
    QString speechVoice;           // назва голосу; порожньо = за замовчуванням
    int videoRate{100};            // відео: запам'ятована швидкість 50..300 %
    bool videoAutoFullscreen{false}; // відео: повний екран при запуску користувачем
    int tabArchiveDays{0};         // вкладки: автоархівація неактивних вкладок через N днів (0 — вимкнено)
    bool subtitleAuto{true};       // відео: сам вмикати доріжку субтитрів потрібної мови
    QString subtitleLang{QStringLiteral("uk")};
    int subtitleSize{100};         // 50..300 %
    QString subtitleColor{QStringLiteral("white")};  // white | yellow | cyan | green
    int subtitleBackground{60};    // 0..100 %
    bool mouseGestures{true};      // жести миші: права кнопка + рух (Назад/Вперед/Нова вкладка тощо)
    bool videoGestures{true};      // відео: колесо в повноекранному режимі — гучність, Shift — перемотування, Ctrl — яскравість
    QString aiModel{QStringLiteral("claude-haiku-5-5")};  // модель AI-асистента
    bool aiConsent{false};         // згода на надсилання тексту сторінок до API Anthropic
    bool clearDataOnExit{false};
    bool webglEnabled{true};
    QString translateTarget{QStringLiteral("uk")};  // language pages are translated into
    bool translateOffer{true};                      // suggest translating foreign pages
    bool extensionsEnabled{true};
    bool sleepingTabs{true};       // freeze / discard background tabs after a while
    int sleepAfterMinutes{10};     // 1..240
    // Appearance
    QString themeMode{QStringLiteral("system")};   // system | light | dark
    QString accentColor{QStringLiteral("#2f6df6")};  // #RRGGBB
    QString backgroundImage;                       // custom image: copy inside the profile; empty = none
    bool accentFromImage{false};                   // take the accent from the image
    QString startBackground{QStringLiteral("neon_shield")};  // none | built-in id | custom
    bool fingerprintProtection{true};              // farble canvas / audio / WebGL / hardware fingerprints
    bool approximateLocation{false};               // coarsen geolocation given to sites (~1.5 km)
    int permissionAutoRevokeDays{30};              // 0 = never; idle "allow" rules are revoked after N days
    int backgroundDim{25};                         // 0..80, % of the darkening layer over the background
    QString backgroundFit{QStringLiteral("cover")};  // cover | contain | stretch | center
    int backgroundZoom{100};                       // 100..300 %, extra scale around the focal point
    int backgroundPosX{50};                        // 0..100 %, focal point (horizontal)
    int backgroundPosY{50};                        // 0..100 %, focal point (vertical)
    int backgroundBlur{0};                         // 0..20 px
};

// Allowed values of Settings::backgroundFit.
const QStringList &backgroundFitModes();

// Built-in start-page backgrounds (same set as the Android app). "none" and
// "custom" are valid values of Settings::startBackground but are not built in.
const QStringList &builtInBackgroundIds();
// Animated (CSS-only) backgrounds: no image file, drawn by the start page itself.
const QStringList &animatedBackgroundIds();
bool isValidStartBackground(const QString &id);

Settings loadSettings(const QString &path);
bool saveSettings(const QString &path, const Settings &settings);

// Policy values always win over user values.
Settings applyPolicy(Settings settings, const Policy &policy);

// Edited settings minus policy-controlled fields (restored from `user`), so
// policy values are never written into the user's own settings file.
Settings withoutPolicyFields(Settings edited, const Settings &user,
                             const Policy &policy);

} // namespace dmu
