#include "theme.h"

#include <QApplication>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QGuiApplication>
#include <QImageReader>
#include <QPainter>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>

#include <algorithm>

namespace dmu::theme {

namespace {
constexpr qint64 MaximumImageFileBytes = 40 * 1024 * 1024;
// The start page is loaded with setHtml(), which refuses content above 2 MB; base64 adds a third,
// so a background must stay below ~1.4 MB to be shown at all.
constexpr qint64 MaximumDataUrlBytes = 1400 * 1024;
constexpr int MaximumLibraryItems = 40;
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

namespace {
// The platform (Windows: a change of the system colour scheme or accent) may replace the application palette
// behind our back; the theme the user chose must stay. Reacts only when the palette differs from the wanted one.
class ThemeGuard final : public QObject
{
public:
    Settings settings;
    bool busy{false};

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == qApp && !busy
            && (event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::ThemeChange)) {
            const QPalette wanted = buildPalette(effectiveDark(settings.themeMode), effectiveAccent(settings));
            const QPalette current = QApplication::palette();
            if (current.color(QPalette::Window) != wanted.color(QPalette::Window)
                || current.color(QPalette::Highlight) != wanted.color(QPalette::Highlight)
                || current.color(QPalette::Text) != wanted.color(QPalette::Text)) {
                busy = true;
                QApplication::setPalette(wanted);
                busy = false;
            }
        }
        return false;
    }
};
} // namespace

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
    static ThemeGuard *guard = [] {
        auto *g = new ThemeGuard;
        g->setParent(qApp);
        qApp->installEventFilter(g);
        return g;
    }();
    guard->settings = settings;
    guard->busy = true;
    QApplication::setPalette(buildPalette(dark, accent));
    guard->busy = false;
    qApp->setStyleSheet(QStringLiteral(
        "QProgressBar{border:0;background:transparent}"
        "QProgressBar::chunk{background:%1}").arg(accent.name()));
}

namespace {
// Re-encodes `image` as JPEG that fits MaximumDataUrlBytes: lowers the quality first, then the size.
bool saveJpegWithinLimit(QImage image, const QString &destination)
{
    image = image.convertToFormat(QImage::Format_RGB32);
    for (int attempt = 0; attempt < 4; ++attempt) {
        for (const int quality : {85, 70, 55, 40}) {
            QByteArray bytes;
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::WriteOnly);
            if (!image.save(&buffer, "JPEG", quality)) return false;
            if (bytes.size() <= MaximumDataUrlBytes) {
                QFile file(destination);
                return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
            }
        }
        image = image.scaled(image.size() * 0.75, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (image.width() < 64 || image.height() < 64) break;
    }
    return false;
}

QImage readStillImage(const QString &source, QString *error)
{
    QImageReader reader(source);
    reader.setAutoTransform(true);  // respect the EXIF orientation of photos
    QImage image = reader.read();
    if (image.isNull()) {
        if (error) *error = QStringLiteral("Не вдалося прочитати зображення");
        return {};
    }
    if (image.width() < 64 || image.height() < 64) {
        if (error) *error = QStringLiteral("Зображення замале");
        return {};
    }
    if (image.width() > MaximumBackgroundSize.width() || image.height() > MaximumBackgroundSize.height()) {
        image = image.scaled(MaximumBackgroundSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return image;
}
} // namespace

QString imageMimeType(const QByteArray &bytes)
{
    if (bytes.size() < 16) return {};
    const auto at = [&](int i) { return static_cast<uchar>(bytes[i]); };
    if (at(0) == 0xFF && at(1) == 0xD8) return QStringLiteral("image/jpeg");
    if (bytes.startsWith("\x89PNG\r\n\x1a\n")) return QStringLiteral("image/png");
    if (bytes.startsWith("GIF87a") || bytes.startsWith("GIF89a")) return QStringLiteral("image/gif");
    if (bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WEBP") return QStringLiteral("image/webp");
    return {};
}

bool isAnimatedImageBytes(const QByteArray &bytes)
{
    const QString mime = imageMimeType(bytes);
    if (mime == QLatin1String("image/gif")) {
        QByteArray copy = bytes;
        QBuffer buffer(&copy);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "gif");
        return reader.imageCount() > 1;
    }
    if (mime == QLatin1String("image/webp")) {
        // VP8X header with the animation flag, or an ANIM chunk
        return (bytes.mid(12, 4) == "VP8X" && bytes.size() > 20 && (static_cast<uchar>(bytes[20]) & 0x02))
            || bytes.left(4096).contains("ANIM");
    }
    if (mime == QLatin1String("image/png")) {
        const int idat = bytes.indexOf("IDAT");
        const int actl = bytes.indexOf("acTL");
        return actl > 0 && (idat < 0 || actl < idat);  // animation control chunk precedes the image data
    }
    return false;
}

bool isAnimatedImageFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaximumDataUrlBytes) return false;
    return isAnimatedImageBytes(file.readAll());
}

bool importBackground(const QString &source, const QString &destination, QString *error)
{
    const auto fail = [&](const QString &message) { if (error) *error = message; return false; };
    const QFileInfo info(source);
    if (!info.isFile() || info.size() > MaximumImageFileBytes) {
        return fail(QStringLiteral("Файл не знайдено або він завеликий (понад 40 МБ)"));
    }
    const QImage image = readStillImage(source, error);
    if (image.isNull()) return false;
    if (!QDir().mkpath(QFileInfo(destination).absolutePath())) return fail(QStringLiteral("Немає доступу до каталогу профілю"));
    if (!saveJpegWithinLimit(image, destination)) return fail(QStringLiteral("Не вдалося зберегти зображення"));
    return true;
}

QStringList libraryImages(const QString &libraryDir)
{
    QStringList result;
    const QFileInfoList entries = QDir(libraryDir).entryInfoList({QStringLiteral("bg_*")}, QDir::Files, QDir::Name | QDir::Reversed);
    for (const QFileInfo &entry : entries) {
        const QString suffix = entry.suffix().toLower();
        if (suffix == QLatin1String("jpg") || suffix == QLatin1String("png") || suffix == QLatin1String("gif")
            || suffix == QLatin1String("webp")) {
            result.append(entry.absoluteFilePath());
        }
    }
    return result;  // names carry a timestamp: newest first
}

bool importToLibrary(const QString &source, const QString &libraryDir, QString *savedPath, QString *notice, QString *error)
{
    const auto fail = [&](const QString &message) { if (error) *error = message; return false; };
    if (notice) notice->clear();
    const QFileInfo info(source);
    if (!info.isFile() || info.size() > MaximumImageFileBytes) {
        return fail(QStringLiteral("Файл не знайдено або він завеликий (понад 40 МБ)"));
    }
    if (libraryImages(libraryDir).size() >= MaximumLibraryItems) {
        return fail(QStringLiteral("Бібліотека заповнена (%1 зображень): видаліть непотрібні").arg(MaximumLibraryItems));
    }
    if (!QDir().mkpath(libraryDir)) return fail(QStringLiteral("Немає доступу до каталогу профілю"));

    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMddHHmmsszzz"));
    const auto target = [&](const QString &extension) { return QDir(libraryDir).filePath(QStringLiteral("bg_%1.%2").arg(stamp, extension)); };

    QFile in(source);
    if (!in.open(QIODevice::ReadOnly)) return fail(QStringLiteral("Не вдалося прочитати файл"));
    const QByteArray whole = in.readAll();  // at most 40 MB (checked above)
    in.close();
    const QString mime = imageMimeType(whole);
    const bool animated = !mime.isEmpty() && mime != QLatin1String("image/jpeg") && isAnimatedImageBytes(whole);

    // Animated picture: kept byte for byte so that the page can play it.
    if (animated && whole.size() <= MaximumDataUrlBytes) {
        const QString extension = mime == QLatin1String("image/gif") ? QStringLiteral("gif")
            : mime == QLatin1String("image/webp") ? QStringLiteral("webp") : QStringLiteral("png");
        const QString path = target(extension);
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(whole) != whole.size()) {
            return fail(QStringLiteral("Не вдалося зберегти зображення"));
        }
        if (savedPath) *savedPath = path;
        return true;
    }

    // Everything else becomes a still JPEG; an animation that is too large keeps only its first frame.
    QString readError;
    const QImage image = readStillImage(source, &readError);
    if (image.isNull()) return fail(readError);
    if (animated && notice) {
        *notice = QStringLiteral("Анімація більша за 1,4 МБ: збережено лише перший кадр. Для анімації оберіть менший файл.");
    }
    const QString path = target(QStringLiteral("jpg"));
    if (!saveJpegWithinLimit(image, path)) return fail(QStringLiteral("Не вдалося зберегти зображення"));
    if (savedPath) *savedPath = path;
    return true;
}

bool removeFromLibrary(const QString &libraryDir, const QString &path)
{
    const QFileInfo info(path);
    if (!info.isFile() || info.absolutePath() != QFileInfo(libraryDir).absoluteFilePath()) return false;  // never outside the library
    return QFile::remove(info.absoluteFilePath());
}

QImage renderBackground(const QImage &source, const QSize &target, const QString &fit, int zoom, int posX, int posY)
{
    QImage canvas(target.expandedTo(QSize(1, 1)), QImage::Format_RGB32);
    canvas.fill(QColor(QStringLiteral("#202124")));
    if (source.isNull()) return canvas;
    const double tw = canvas.width(), th = canvas.height();
    const double sw = source.width(), sh = source.height();
    double w = sw, h = sh;
    if (fit == QLatin1String("contain")) {
        const double k = std::min(tw / sw, th / sh);
        w = sw * k; h = sh * k;
    } else if (fit == QLatin1String("stretch")) {
        w = tw; h = th;
    } else if (fit != QLatin1String("center")) {  // cover (default)
        const double k = std::max(tw / sw, th / sh);
        w = sw * k; h = sh * k;
    }
    const double z = std::clamp(zoom, 100, 300) / 100.0;
    w *= z; h *= z;
    const double x = (tw - w) * std::clamp(posX, 0, 100) / 100.0;  // same rule as CSS background-position
    const double y = (th - h) * std::clamp(posY, 0, 100) / 100.0;
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(QRectF(x, y, w, h), source);
    return canvas;
}

bool saveEditedImage(const QImage &image, const QString &libraryDir, QString *savedPath)
{
    if (image.isNull() || !QDir().mkpath(libraryDir)) return false;
    const QString path = QDir(libraryDir).filePath(QStringLiteral("bg_%1.jpg")
        .arg(QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMddHHmmsszzz"))));
    if (!saveJpegWithinLimit(image, path)) return false;
    if (savedPath) *savedPath = path;
    return true;
}

QString backgroundDataUrl(const QString &path)
{
    if (path.isEmpty()) return {};
    // Start pages are built often (every new tab); decoding and base64 of a 1.4 MB picture each time is wasted work.
    // One entry is enough: the same picture is used by all tabs. The key changes whenever the file does.
    struct Cached { QString path; qint64 size{-1}; QDateTime modified; QString url; };
    static Cached cache;
    const QFileInfo info(path);
    if (cache.size == info.size() && cache.modified == info.lastModified() && cache.path == path) return cache.url;

    const auto result = [&]() -> QString {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > MaximumDataUrlBytes) return {};
        const QByteArray bytes = file.readAll();
        const QString mime = imageMimeType(bytes);  // JPEG, PNG, GIF or WebP; anything else is refused
        if (mime.isEmpty()) return {};
        if (mime == QLatin1String("image/webp")) {
            const QByteArray chunk = bytes.mid(12, 4);
            if (chunk != "VP8 " && chunk != "VP8L" && chunk != "VP8X") return {};
        } else {
            QByteArray copy = bytes;  // the decoder must recognise the content, a matching header alone is not enough
            QBuffer buffer(&copy);
            buffer.open(QIODevice::ReadOnly);
            if (QImageReader(&buffer).read().isNull()) return {};  // first frame must decode
        }
        return QStringLiteral("data:%1;base64,").arg(mime) + QString::fromLatin1(bytes.toBase64());
    }();
    cache = {path, info.size(), info.lastModified(), result};
    return result;
}

QString startBackgroundDataUrl(const Settings &settings)
{
    if (settings.startBackground == QLatin1String("custom")) return backgroundDataUrl(settings.backgroundImage);
    return backgroundDataUrl(backgroundResourcePath(settings.startBackground, false));
}

} // namespace dmu::theme
