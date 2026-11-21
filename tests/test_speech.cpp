#include "core/speech.h"

#include <QSignalSpy>
#include <QtTest>

using namespace dmu::speech;

namespace {

// Підставний синтезатор: запам'ятовує виклики, завершення фрагментів тест запускає вручну.
class FakeBackend : public Backend
{
public:
    struct Call { QString text; int rate; int pitch; QString voice; QString lang; quint64 token; };

    bool ready{true};
    bool speakResult{true};
    int initCalls{0};
    int stopCalls{0};
    QList<Call> calls;

    void initialize() override { ++initCalls; }
    bool isReady() const override { return ready; }
    bool speak(const QString &text, int rate, int pitch, const QString &voice, const QString &lang, quint64 token) override
    {
        calls.append({text, rate, pitch, voice, lang, token});
        return speakResult;
    }
    void stop() override { ++stopCalls; }
    QStringList voices(const QString &) override { return {"Anna", "Boris"}; }

    void completeInit(bool ok)
    {
        ready = ok;
        emit initialized(ok);
    }
    void finishLast() { emit finished(calls.last().token); }
};

QStringList texts(const QList<Item> &items)
{
    QStringList t;
    for (const Item &i : items)
        t << i.text;
    return t;
}

} // namespace

class SpeechTest : public QObject
{
    Q_OBJECT

private slots:
    void buildSkipsEmptyAndSymbolOnlyParagraphsKeepingIndices()
    {
        const QList<Item> items = Plan::build({"  Hello   world ", "", "***", "\n\t", "Second", "42"});
        QCOMPARE(items.size(), 3);
        QCOMPARE(items[0], (Item{0, "Hello world"}));
        QCOMPARE(items[1], (Item{4, "Second"}));
        QCOMPARE(items[2], (Item{5, "42"}));
    }

    void buildHonoursLimits()
    {
        QStringList many;
        for (int i = 0; i < Plan::MaxParagraphs + 50; ++i)
            many << "word";
        QCOMPARE(Plan::build(many).size(), Plan::MaxParagraphs);

        const QString big(100'000, 'a');
        const QList<Item> items = Plan::build({big, big, big, big});
        // Бюджет 250 000 символів: четвертий абзац уже не потрапляє.
        QVERIFY(items.size() < 4 * 100'000 / Plan::MaxUtterance + 4);
        QCOMPARE(items.last().para, 2);
    }

    void splitLongPrefersSentenceThenSpaceThenHardCut()
    {
        QCOMPARE(Plan::splitLong("short", 100), QStringList{"short"});

        const QString sentences = "Aaaaaaaaaa bbbbbb. Cccccccccc dddddd. Eeeeeeeeee ffffff.";
        const QStringList bySentence = Plan::splitLong(sentences, 40);
        QCOMPARE(bySentence, (QStringList{"Aaaaaaaaaa bbbbbb. Cccccccccc dddddd.", "Eeeeeeeeee ffffff."}));

        const QString words = "aaaa bbbb cccc dddd eeee ffff gggg hhhh";
        for (const QString &p : Plan::splitLong(words, 15))
            QVERIFY(p.size() <= 15 && !p.startsWith(' ') && !p.endsWith(' '));

        const QString noBreaks(100, 'x');
        const QStringList hard = Plan::splitLong(noBreaks, 30);
        QCOMPARE(hard.join(QString()), noBreaks);
        for (const QString &p : hard)
            QVERIFY(p.size() <= 30);
    }

    void splitLongNeverLosesOrDuplicatesText()
    {
        QString text;
        for (int i = 0; i < 400; ++i)
            text += QString("Речення номер %1. ").arg(i);
        text = text.trimmed();
        const QStringList parts = Plan::splitLong(text, 200);
        QCOMPARE(parts.join(' ').simplified(), text.simplified());
    }

    void paragraphNavigation()
    {
        const QList<Item> items{{0, "a1"}, {0, "a2"}, {1, "b1"}, {3, "c1"}, {3, "c2"}};
        QCOMPARE(Plan::nextParagraph(items, 0), 2);
        QCOMPARE(Plan::nextParagraph(items, 2), 3);
        QCOMPARE(Plan::nextParagraph(items, 4), -1);
        QCOMPARE(Plan::nextParagraph(items, 99), -1);

        QCOMPARE(Plan::previousParagraph(items, 1), 0);   // всередині абзацу: його початок
        QCOMPARE(Plan::previousParagraph(items, 2), 0);   // на початку: початок попереднього
        QCOMPARE(Plan::previousParagraph(items, 4), 3);
        QCOMPARE(Plan::previousParagraph(items, 0), 0);
        QCOMPARE(Plan::previousParagraph(items, 99), 0);

        QCOMPARE(Plan::indexOfParagraph(items, 1), 2);
        QCOMPARE(Plan::indexOfParagraph(items, 2), 3);    // абзацу 2 немає — наступний
        QCOMPARE(Plan::indexOfParagraph(items, 50), 0);
    }

    void rateStepsAndQtMapping()
    {
        QCOMPARE(Rate::step(100, +1), 125);
        QCOMPARE(Rate::step(100, -1), 75);
        QCOMPARE(Rate::step(300, +1), 300);
        QCOMPARE(Rate::step(50, -1), 50);
        QCOMPARE(Rate::step(110, +1), 125);  // між кроками
        QCOMPARE(Rate::step(110, -1), 100);
        QCOMPARE(Rate::step(9999, -1), 250);

        QCOMPARE(Rate::toQtRate(100), 0.0);
        QCOMPARE(Rate::toQtRate(50), -1.0);
        QCOMPARE(Rate::toQtRate(300), 1.0);
        QCOMPARE(Rate::toQtRate(1), -1.0);    // обмежується
        QCOMPARE(Rate::toQtRate(5000), 1.0);
        QVERIFY(Rate::toQtRate(150) > 0 && Rate::toQtRate(150) < 1);
        QCOMPARE(Rate::toQtPitch(100), 0.0);
        QCOMPARE(Rate::toQtPitch(200), 1.0);
        QCOMPARE(Rate::toQtPitch(50), -0.5);
    }

    void playsAllItemsInOrderThenEnds()
    {
        FakeBackend b;
        Controller c(&b);
        QSignalSpy ended(&c, &Controller::ended);
        QSignalSpy paras(&c, &Controller::paragraphStarted);
        QSignalSpy active(&c, &Controller::activeChanged);

        c.start("T", "uk-UA", {"One.", "", "Two."});
        QCOMPARE(c.mode(), Controller::Mode::Playing);
        QCOMPARE(b.calls.size(), 1);
        QCOMPARE(b.calls[0].text, QString("One."));
        QCOMPARE(b.calls[0].lang, QString("uk-UA"));
        b.finishLast();
        QCOMPARE(b.calls.size(), 2);
        QCOMPARE(b.calls[1].text, QString("Two."));
        b.finishLast();
        QCOMPARE(c.mode(), Controller::Mode::Idle);
        QCOMPARE(ended.size(), 1);
        QCOMPARE(paras.size(), 2);
        QCOMPARE(paras[0][0].toInt(), 0);
        QCOMPARE(paras[1][0].toInt(), 2);
        QCOMPARE(active.size(), 2);  // true, потім false
    }

    void paragraphSignalFiresOncePerParagraphForLongText()
    {
        FakeBackend b;
        Controller c(&b);
        QSignalSpy paras(&c, &Controller::paragraphStarted);
        c.start("T", "", {QString("слово. ").repeated(2000)});  // довгий абзац → кілька фрагментів
        QVERIFY(c.count() > 1);
        while (c.mode() == Controller::Mode::Playing)
            b.finishLast();
        QCOMPARE(paras.size(), 1);
    }

    void pauseStopsAndIgnoresStaleFinish()
    {
        FakeBackend b;
        Controller c(&b);
        c.start("T", "", {"A one", "B two"});
        const quint64 oldToken = b.calls.last().token;
        const int stopsBefore = b.stopCalls;
        c.pause();
        QCOMPARE(c.mode(), Controller::Mode::Paused);
        QVERIFY(b.stopCalls > stopsBefore);

        emit b.finished(oldToken);  // фрагмент «долетів» після паузи
        QCOMPARE(c.index(), 0);
        QCOMPARE(b.calls.size(), 1);

        c.resume();
        QCOMPARE(c.mode(), Controller::Mode::Playing);
        QCOMPARE(b.calls.size(), 2);
        QCOMPARE(b.calls[1].text, QString("A one"));  // продовження з того ж фрагмента
        QVERIFY(b.calls[1].token != oldToken);
        emit b.finished(oldToken);                    // старий токен усе ще ігнорується
        QCOMPARE(c.index(), 0);
        b.finishLast();
        QCOMPARE(c.index(), 1);
    }

    void toggleAndInvalidTransitions()
    {
        FakeBackend b;
        Controller c(&b);
        c.pause();   // у стані Idle нічого не робить
        c.resume();
        QCOMPARE(c.mode(), Controller::Mode::Idle);
        c.start("T", "", {"x1", "y2"});
        c.toggle();
        QCOMPARE(c.mode(), Controller::Mode::Paused);
        c.toggle();
        QCOMPARE(c.mode(), Controller::Mode::Playing);
        c.resume();  // уже грає — без повторного speak
        QCOMPARE(b.calls.size(), 2);
    }

    void nextAndPreviousJumpByParagraph()
    {
        FakeBackend b;
        Controller c(&b);
        c.start("T", "", {"p0 a", "p1 b", "p2 c"});
        c.next();
        QCOMPARE(b.calls.last().text, QString("p1 b"));
        c.next();
        QCOMPARE(b.calls.last().text, QString("p2 c"));
        c.previous();  // на початку абзацу → початок попереднього
        QCOMPARE(b.calls.last().text, QString("p1 b"));
        QSignalSpy ended(&c, &Controller::ended);
        c.next();
        c.next();  // кінець сторінки → зупинка
        QCOMPARE(c.mode(), Controller::Mode::Idle);
        QCOMPARE(ended.size(), 1);
    }

    void jumpWhilePausedMovesPositionWithoutSpeaking()
    {
        FakeBackend b;
        Controller c(&b);
        c.start("T", "", {"p0 a", "p1 b"});
        c.pause();
        QSignalSpy paras(&c, &Controller::paragraphStarted);
        c.next();
        QCOMPARE(c.currentParagraph(), 1);
        QCOMPARE(paras.size(), 1);    // підсвічування оновлюється
        QCOMPARE(b.calls.size(), 1);  // але мовлення не стартує
        c.resume();
        QCOMPARE(b.calls.last().text, QString("p1 b"));
    }

    void startsFromRequestedParagraph()
    {
        FakeBackend b;
        Controller c(&b);
        c.start("T", "", {"p0 a", "p1 b", "p2 c"}, 2);
        QCOMPARE(b.calls.last().text, QString("p2 c"));
    }

    void emptyPageReportsError()
    {
        FakeBackend b;
        Controller c(&b);
        c.start("T", "", {"", "***"});
        QCOMPARE(c.mode(), Controller::Mode::Idle);
        QVERIFY(!c.error().isEmpty());
        QVERIFY(b.calls.isEmpty());
    }

    void asyncInitializationDefersFirstUtterance()
    {
        FakeBackend b;
        b.ready = false;
        Controller c(&b);
        c.start("T", "", {"hello"});
        QCOMPARE(c.mode(), Controller::Mode::Loading);
        QCOMPARE(b.initCalls, 1);
        QVERIFY(b.calls.isEmpty());
        c.start("T2", "", {"newer"});   // повторний start під час ініціалізації
        QCOMPARE(b.initCalls, 1);       // ініціалізація не дублюється
        b.completeInit(true);
        QCOMPARE(c.mode(), Controller::Mode::Playing);
        QCOMPARE(b.calls.size(), 1);
        QCOMPARE(b.calls[0].text, QString("newer"));  // остання дія виграє
    }

    void stopDuringInitializationSpeaksNothing()
    {
        FakeBackend b;
        b.ready = false;
        Controller c(&b);
        c.start("T", "", {"hello"});
        c.stop();
        b.completeInit(true);
        QCOMPARE(c.mode(), Controller::Mode::Idle);
        QVERIFY(b.calls.isEmpty());
    }

    void initializationFailureReportsError()
    {
        FakeBackend b;
        b.ready = false;
        Controller c(&b);
        QSignalSpy ended(&c, &Controller::ended);
        c.start("T", "", {"hello"});
        b.completeInit(false);
        QCOMPARE(c.mode(), Controller::Mode::Idle);
        QVERIFY(c.error().contains("недоступний"));
        QCOMPARE(ended.size(), 1);
    }

    void speakFailureStops()
    {
        FakeBackend b;
        b.speakResult = false;
        Controller c(&b);
        c.start("T", "", {"hello"});
        QCOMPARE(c.mode(), Controller::Mode::Idle);
        QVERIFY(!c.error().isEmpty());
    }

    void backendErrorStopsOnlyForCurrentToken()
    {
        FakeBackend b;
        Controller c(&b);
        c.start("T", "", {"a1", "b2"});
        emit b.failed(0xDEAD);  // чужий токен
        QCOMPARE(c.mode(), Controller::Mode::Playing);
        emit b.failed(b.calls.last().token);
        QCOMPARE(c.mode(), Controller::Mode::Idle);
        QVERIFY(c.error().contains("Помилка"));
    }

    void applySettingsRestartsCurrentFragmentWithNewValues()
    {
        FakeBackend b;
        Controller c(&b);
        c.start("T", "", {"hello"});
        QCOMPARE(b.calls.last().rate, 100);
        Controller::Settings s;
        s.rate = 175;
        s.pitch = 120;
        s.voice = "Anna";
        c.setSettings(s);
        c.applySettings();
        QCOMPARE(b.calls.size(), 2);
        QCOMPARE(b.calls.last().rate, 175);
        QCOMPARE(b.calls.last().pitch, 120);
        QCOMPARE(b.calls.last().voice, QString("Anna"));

        c.pause();
        c.applySettings();  // на паузі нічого не відтворюється
        QCOMPARE(b.calls.size(), 2);
    }

    void newStartReplacesPreviousSession()
    {
        FakeBackend b;
        Controller c(&b);
        c.start("A", "", {"first"});
        const quint64 old = b.calls.last().token;
        c.start("B", "", {"second"});
        QCOMPARE(c.title(), QString("B"));
        emit b.finished(old);  // застарілий токен попередньої сесії
        QCOMPARE(b.calls.size(), 2);
        QCOMPARE(c.index(), 0);
    }
};

QTEST_GUILESS_MAIN(SpeechTest)
#include "test_speech.moc"
