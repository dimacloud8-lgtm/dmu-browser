#include "theme.h"

#include <QApplication>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>

#include <algorithm>

namespace dmu::theme {

namespace {
constexpr qint64 MaximumImageFileBytes = 40 * 1024 * 1024;
constexpr qint64 MaximumDataUrlBytes = 3 * 1024 * 1024;
constexpr QSize MaximumBackgroundSize{1920, 1200};

QPalette &systemPalette()
{
    static QPalette palette = QGuiApplication::palette();
    return palette;
}

double relativeLuminance(const QColor &color)
{
    return 0.2126 * color.redF() + 0.7152 * color.greenF() + 0.0722 * color.blueF();
}
} // namespace

const QList<Background> &backgrounds()
{
    static const QList<Background> list{
        {QStringLiteral("neon_shield"), QStringLiteral("Неоновий щит"), false},
        {QStringLiteral("app_icon"), QStringLiteral("Орбіта DMU"), false},
        {QStringLiteral("cyber_grid"), QStringLiteral("Кібер-сітка"), false},
        {QStringLiteral("aurora"), QStringLiteral("Полярне сяйво"), false},
        {QStringLiteral("circuit"), QStringLiteral("Схема"), false},
        {QStringLiteral("dawn"), QStringLiteral("Світанок"), true},
        {QStringLiteral("anim_aurora"), QStringLiteral("Живе сяйво ▶"), false, true},
        {QStringLiteral("anim_stars"), QStringLiteral("Зоряний політ ▶"), false, true},
        {QStringLiteral("anim_grid"), QStringLiteral("Рухома сітка ▶"), false, true},
        {QStringLiteral("anim_waves"), QStringLiteral("Хвилі ▶"), false, true},
    };
    return list;
}

const QList<ThemePreset> &themePresets()
{
    static const QList<ThemePreset> list{
        {QStringLiteral("Неоновий щит"), QStringLiteral("dark"), QColor("#2f6df6"), QStringLiteral("neon_shield")},
        {QStringLiteral("Орбіта DMU"), QStringLiteral("dark"), QColor("#00b0ff"), QStringLiteral("app_icon")},
        {QStringLiteral("Кібер-сітка"), QStringLiteral("dark"), QColor("#ff3ea5"), QStringLiteral("cyber_grid")},
        {QStringLiteral("Полярне сяйво"), QStringLiteral("dark"), QColor("#1de9b6"), QStringLiteral("aurora")},
        {QStringLiteral("Схема"), QStringLiteral("dark"), QColor("#2f6df6"), QStringLiteral("circuit")},
        {QStringLiteral("Світанок"), QStringLiteral("light"), QColor("#2f6df6"), QStringLiteral("dawn")},
        {QStringLiteral("Живе сяйво ▶"), QStringLiteral("dark"), QColor("#1de9b6"), QStringLiteral("anim_aurora")},
        {QStringLiteral("Рухома сітка ▶"), QStringLiteral("dark"), QColor("#ff3ea5"), QStringLiteral("anim_grid")},
    };
    return list;
}

QString backgroundResourcePath(const QString &id, bool thumbnail)
{
    const bool builtIn = builtInBackgroundIds().contains(id);
    if (!builtIn && !(thumbnail && animatedBackgroundIds().contains(id))) return {};
    return QStringLiteral(":/backgrounds/%1%2.jpg").arg(thumbnail ? QStringLiteral("th_") : QString(), id);
}

bool isLightBackground(const QString &id)
{
    for (const Background &background : backgrounds()) {
        if (background.id == id) return background.light;
    }
    return false;
}

const QList<Preset> &presets()
{
    static const QList<Preset> list{
        {QStringLiteral("Синя"), QColor("#2f6df6")},
        {QStringLiteral("Бірюзова"), QColor("#0ea5a4")},
        {QStringLiteral("Зелена"), QColor("#2e9d57")},
        {QStringLiteral("Помаранчева"), QColor("#f08a24")},
        {QStringLiteral("Червона"), QColor("#e5484d")},
        {QStringLiteral("Рожева"), QColor("#e255a1")},
        {QStringLiteral("Фіолетова"), QColor("#8b5cf6")},
        {QStringLiteral("Графітова"), QColor("#5f6b7a")},
    };
    return list;
}

void initialize() { (void)systemPalette(); }

bool effectiveDark(const QString &mode)
{
    if (mode == QLatin1String("dark")) return true;
    if (mode == QLatin1String("light")) return false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    if (const auto *hints = QGuiApplication::styleHints()) {
        const Qt::ColorScheme scheme = hints->colorScheme();
        if (scheme == Qt::ColorScheme::Dark) return true;
        if (scheme == Qt::ColorScheme::Light) return false;
    }
#endif
    return systemPalette().color(QPalette::Window).lightness() < 128;
}

QPalette buildPalette(bool dark, const QColor &accent)
{
    QPalette p;
    const QColor window = dark ? QColor("#1f2125") : QColor("#f3f4f6");
    const QColor base = dark ? QColor("#17191c") : QColor("#ffffff");
    const QColor text = dark ? QColor("#e8eaed") : QColor("#1b1d21");
    const QColor button = dark ? QColor("#2a2d33") : QColor("#e6e8ec");
    const QColor muted = dark ? QColor("#8a8f98") : QColor("#6b7280");

    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, dark ? QColor("#202328") : QColor("#f0f1f4"));
    p.setColor(QPalette::ToolTipBase, dark ? QColor("#2a2d33") : QColor("#ffffdc"));
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, QColor("#ff5555"));
    p.setColor(QPalette::PlaceholderText, muted);
    p.setColor(QPalette::Link, accent.lighter(dark ? 150 : 100));
    p.setColor(QPalette::LinkVisited, accent.darker(dark ? 100 : 140));
    p.setColor(QPalette::Highlight, accent);
    p.setColor(QPalette::HighlightedText, relativeLuminance(accent) > 0.6 ? QColor("#000000") : QColor("#ffffff"));
    p.setColor(QPalette::Light, dark ? QColor("#3a3e46") : QColor("#ffffff"));
    p.setColor(QPalette::Midlight, dark ? QColor("#30343a") : QColor("#f5f6f8"));
    p.setColor(QPalette::Mid, dark ? QColor("#25282d") : QColor("#c9ccd2"));
    p.setColor(QPalette::Dark, dark ? QColor("#101215") : QColor("#9aa0a9"));
    p.setColor(QPalette::Shadow, QColor("#000000"));
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        p.setColor(QPalette::Disabled, role, muted);
    }
    p.setColor(QPalette::Disabled, QPalette::Highlight, muted);
    return p;
}

QColor accentFromImage(const QImage &image)
{
    if (image.isNull()) return {};
    const QImage small = image.scaled(48, 48, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_RGB32);
    double r = 0, g = 0, b = 0, weightSum = 0;
    double ar = 0, ag = 0, ab = 0;
    for (int y = 0; y < small.height(); ++y) {
        for (int x = 0; x < small.width(); ++x) {
            const QColor c = small.pixelColor(x, y);
            ar += c.redF(); ag += c.greenF(); ab += c.blueF();
            // Weight vivid mid-tones: grey, near-white and near-black pixels say little.
            const double weight = c.hsvSaturationF() * (1.0 - std::abs(c.valueF() - 0.6));
            r += c.redF() * weight; g += c.greenF() * weight; b += c.blueF() * weight;
            weightSum += weight;
        }
    }
    const double pixels = small.width() * small.height();
    QColor color = weightSum > pixels * 0.02
        ? QColor::fromRgbF(r / weightSum, g / weightSum, b / weightSum)
        : QColor::fromRgbF(ar / pixels, ag / pixels, ab / pixels);
    // Keep the accent readable as a button/selection colour.
    float h, s, v, a;
    color.getHsvF(&h, &s, &v, &a);
    return QColor::fromHsvF(std::max(h, 0.f), std::clamp(s, 0.35f, 0.9f), std::clamp(v, 0.45f, 0.85f));
}

bool isAnimatedBackground(const QString &id)
{
    return animatedBackgroundIds().contains(id);
}

bool hasStartBackground(const Settings &settings)
{
    if (isAnimatedBackground(settings.startBackground)) return true;
    return !startBackgroundImage(settings).isNull();
}

QImage startBackgroundImage(const Settings &settings)
{
    if (settings.startBackground == QLatin1String("custom")) {
        return settings.backgroundImage.isEmpty() ? QImage() : QImage(settings.backgroundImage);
    }
    const QString path = backgroundResourcePath(settings.startBackground, false);
    return path.isEmpty() ? QImage() : QImage(path);
}

QColor effectiveAccent(const Settings &settings)
{
    if (settings.accentFromImage) {
        const QColor fromImage = accentFromImage(startBackgroundImage(settings));
        if (fromImage.isValid()) return fromImage;
    }
    const QColor chosen(settings.accentColor);
    return chosen.isValid() ? chosen : presets().first().color;
}

void apply(const Settings &settings)
{
    if (!qApp) return;
    systemPalette();  // make sure the original palette is remembered before overriding it

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // Web pages follow this through prefers-color-scheme.
    const Qt::ColorScheme scheme = settings.themeMode == QLatin1String("dark") ? Qt::ColorScheme::Dark
        : settings.themeMode == QLatin1String("light") ? Qt::ColorScheme::Light
                                                       : Qt::ColorScheme::Unknown;
    QGuiApplication::styleHints()->setColorScheme(scheme);
#endif

    const bool dark = effectiveDark(settings.themeMode);
    const QColor accent = effectiveAccent(settings);

    if (qApp->style()->name().compare(QLatin1String("fusion"), Qt::CaseInsensitive) != 0) {
        if (QStyle *fusion = QStyleFactory::create(QStringLiteral("Fusion"))) QApplication::setStyle(fusion);
    }
    QApplication::setPalette(buildPalette(dark, accent));
    qApp->setStyleSheet(QStringLiteral(
        "QProgressBar{border:0;background:transparent}"
        "QProgressBar::chunk{background:%1}").arg(accent.name()));
}

bool importBackground(const QString &source, const QString &destination, QString *error)
{
    const auto fail = [&](const QString &message) { if (error) *error = message; return false; };
    const QFileInfo info(source);
    if (!info.isFile() || info.size() > MaximumImageFileBytes) {
        return fail(QStringLiteral("Файл не знайдено або він завеликий (понад 40 МБ)"));
    }
    QImage image(source);
    if (image.isNull()) return fail(QStringLiteral("Не вдалося прочитати зображення"));
    if (image.width() < 64 || image.height() < 64) return fail(QStringLiteral("Зображення замале"));
    if (image.width() > MaximumBackgroundSize.width() || image.height() > MaximumBackgroundSize.height()) {
        image = image.scaled(MaximumBackgroundSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (!QDir().mkpath(QFileInfo(destination).absolutePath())) return fail(QStringLiteral("Немає доступу до каталогу профілю"));
    if (!image.convertToFormat(QImage::Format_RGB32).save(destination, "JPEG", 85)) {
        return fail(QStringLiteral("Не вдалося зберегти зображення"));
    }
    return true;
}

QString backgroundDataUrl(const QString &path)
{
    if (path.isEmpty()) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaximumDataUrlBytes) return {};
    const QByteArray bytes = file.readAll();
    if (bytes.size() < 4 || static_cast<uchar>(bytes[0]) != 0xFF || static_cast<uchar>(bytes[1]) != 0xD8) return {};  // JPEG only
    return QStringLiteral("data:image/jpeg;base64,") + QString::fromLatin1(bytes.toBase64());
}

QString startBackgroundDataUrl(const Settings &settings)
{
    if (settings.startBackground == QLatin1String("custom")) return backgroundDataUrl(settings.backgroundImage);
    return backgroundDataUrl(backgroundResourcePath(settings.startBackground, false));
}

} // namespace dmu::theme
