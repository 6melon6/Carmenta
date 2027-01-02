#include "Library.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <QtCore/qt_windows.h>
#include <functional>
#include <cstdio>

namespace {
int assertions = 0;
#define CHECK(test) do { ++assertions; if (!(test)) { \
    std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #test); return false; \
} } while (0)

bool until(const std::function<bool()>& condition, int maxMs = 5000) {
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < maxMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 4);
        QThread::msleep(1);
    }
    return condition();
}
QString role(QAbstractItemModel* m, int row, const QByteArray& name = "fileName") {
    return m->data(m->index(row, 0), m->roleNames().key(name)).toString();
}
QStringList order(QAbstractItemModel* m) {
    QStringList out;
    for (int i = 0; i < m->rowCount(); ++i) out.append(role(m, i));
    return out;
}

bool suite() {
    using namespace Qt::StringLiterals;
    QTemporaryDir dir(QDir::currentPath() + u"/carmenta-unit-XXXXXX"_s);
    CHECK(dir.isValid());
    auto path = [&](const QString& name) { return dir.filePath(name); };
    auto create = [&](const QString& name, int bytes) {
        QFile f(path(name));
        return f.open(QIODevice::WriteOnly | QIODevice::NewOnly) && f.write(QByteArray(bytes,'x')) == bytes;
    };
    CHECK(QDir().mkpath(path("child")));
    CHECK(create("child/电影 🎞 01.MP4", 13));
    CHECK(create("a1.mp4", 16));
    CHECK(create("a2.mkv", 64));
    CHECK(create("a10.mov", 32));
    CHECK(create("a1.srt", 5));
    CHECK(create("ignored.txt", 0));
    CHECK(create("hidden.avi", 7));
    const auto hidden = Library::nativePath(path("hidden.avi")).toStdWString();
    CHECK(SetFileAttributesW(hidden.c_str(), FILE_ATTRIBUTE_HIDDEN) != 0);
    CHECK(Library::localFile(path("child/../a1.mp4")) == path("a1.mp4"));
    CHECK(Library::localFile(path("child/电影 🎞 01.MP4")) == path("child/电影 🎞 01.MP4"));
    CHECK(Library::localFile(path("a1.srt"), true) == path("a1.srt"));
    CHECK(Library::localFile(path("a1.srt")).isEmpty());
    CHECK(Library::localFile(path("hidden.avi")).isEmpty());
    CHECK(Library::localFile(path("a1.mp4:stream.mp4")).isEmpty());
    CHECK(Library::localFile(path("missing.mp4")).isEmpty());
    CHECK(Library::localFile("https://invalid.example/clip.mp4").isEmpty());
    CHECK(Library::localFile("//remote/share/clip.mp4").isEmpty());
    CHECK(Library::localFile("//?/C:/clip.mp4").isEmpty());
    CHECK(Library::localFile("relative.mp4").isEmpty());

    Library lib;
    auto* f = lib.files();
    auto* q = lib.queue();
    int playCalls = 0, subtitleCalls = 0, updates = 0;
    QString playing;
    QObject::connect(&lib, &Library::play, [&](const QString& p) { ++playCalls; playing = p; });
    QObject::connect(&lib, &Library::subtitle, [&](const QString&) { ++subtitleCalls; });
    QObject::connect(&lib, &Library::changed, [&] { ++updates; });
    CHECK(!lib.hasStep(1) && !lib.hasStep(-1));
    lib.browse(path("child"));
    lib.cancel();
    lib.browse(dir.path()); // 旧请求即使已经投递也不得写回。
    CHECK(lib.scanning());
    CHECK(until([&]{ return !lib.scanning() && lib.count() == 5 && role(f,0) == "child" && role(f,2) == "a2.mkv"; }));
    CHECK(role(f,3) == "a10.mov");
    lib.subtitleMode(true);
    lib.activate(1);
    lib.playAll();
    CHECK(!playCalls && lib.queueCount()==0);
    CHECK(until([&]{return lib.count()==2 && role(f,1)=="a1.srt";}));
    lib.subtitleMode(false);
    CHECK(until([&]{return lib.count()==5;}));
    lib.activate(4);
    CHECK(subtitleCalls == 1 && !playCalls);
    lib.enqueue(1);
    lib.enqueue(1);
    CHECK(lib.queueCount() == 1 && playCalls == 0);
    lib.step(1);
    CHECK(playCalls == 1 && lib.current() == 0 && !lib.hasStep(1) && !lib.hasStep(-1));
    lib.setLoop(1);
    CHECK(lib.hasStep(-1) && lib.hasStep(1));
    lib.step(-1);
    CHECK(playCalls == 2 && lib.current() == 0);
    lib.setLoop(0);
    lib.activate(2);
    CHECK(lib.queueCount() == 3 && lib.current() == 1 && playing == path("a2.mkv"));
    lib.step(-1);
    CHECK(lib.current() == 0 && playing == path("a1.mp4"));
    lib.step(-1);
    CHECK(playCalls == 4);
    lib.setLoop(1);
    lib.step(-1);
    CHECK(lib.current() == 2 && playing == path("a10.mov"));
    lib.setLoop(2);
    CHECK(!lib.hasStep(1));
    lib.setLoop(0);

    const int playCount = playCalls;
    lib.move(2,0);
    CHECK(lib.current() == 0 && role(q,0) == "a10.mov");
    lib.playNext(2);
    CHECK(role(q,1) == "a2.mkv");
    lib.move(0,1);
    lib.playNext(0);
    CHECK(lib.current() == 0 && role(q,1) == "a2.mkv");
    lib.sortQueue(2, false);
    CHECK(until([&]{ return role(q,0) == "a1.mp4" && role(q,2) == "a2.mkv"; }));
    CHECK(lib.current() == 1);
    const auto bySize = order(q);
    auto before = updates;
    lib.sortQueue(3, true);
    CHECK(until([&]{ return updates > before; }));
    CHECK(order(q) == bySize);
    lib.shuffle();
    CHECK(until([&]{ return order(q) != bySize; }));
    CHECK(role(q, lib.current()) == "a10.mov");
    lib.sortQueue(0, true);
    CHECK(until([&]{ return role(q,0) == "a10.mov" && role(q,2) == "a1.mp4"; }));
    lib.setQuery("a1");
    lib.setQuery("a2");
    CHECK(until([&]{ return lib.count() == 1 && role(f,0) == "a2.mkv"; }));
    CHECK(lib.queueCount() == 3 && lib.current() == 0);
    lib.browse(path("child"));
    CHECK(until([&]{ return !lib.scanning() && lib.count() == 1; }));
    lib.back();
    CHECK(until([&]{ return !lib.scanning() && lib.count() == 5; }));
    lib.setRecursive(true);
    CHECK(until([&]{ return !lib.scanning() && lib.count() == 6; }));
    lib.refresh();
    CHECK(until([&]{ return !lib.scanning() && lib.count() == 6; }));
    const auto labels = order(f);
    CHECK(QSet<QString>(labels.cbegin(), labels.cend()).size() == labels.size());
    CHECK(lib.queueCount() == 3 && playCalls == playCount);
    lib.remove(0);
    CHECK(lib.current() == -1 && lib.currentPath() == path("a10.mov") && playCalls == playCount);
    CHECK(!lib.hasStep(-1) && lib.hasStep(1));
    lib.step(1);
    CHECK(lib.current() == 0 && playing == path("a2.mkv"));
    lib.clear();
    CHECK(lib.queueCount() == 0 && lib.current() == -1 && !lib.hasStep(1) && playCalls == playCount + 1);
    lib.playAll();
    CHECK(lib.queueCount() == 4 && lib.current() == 0);
    lib.playRow(2);
    lib.stopSelection();
    CHECK(lib.queueCount()==4 && lib.current()==-1 && lib.currentPath().isEmpty());
    lib.step(1);
    CHECK(lib.current()==0);
    return true;
}

bool renameSuite() {
    using namespace Qt::StringLiterals;
    QTemporaryDir temp(QDir::currentPath() + u"/carmenta-rename-XXXXXX"_s);
    CHECK(temp.isValid());
    const QString source = temp.filePath("Clip.MOV");
    const QString other = temp.filePath("Other.MOV");
    {
        QFile a(source), b(other);
        CHECK(a.open(QIODevice::WriteOnly | QIODevice::NewOnly) && a.write("source") == 6);
        CHECK(b.open(QIODevice::WriteOnly | QIODevice::NewOnly) && b.write("other") == 5);
    }
    const auto id = Library::localIdentity(source);
    CHECK(!id.isEmpty() && id != Library::localIdentity(other));
    bool shared = false;
    QString target;
    CHECK(Library::renameLocal(source, "Clip", target, shared, id).isEmpty());
    CHECK(target == source && !shared);
    for (const auto& bad : QStringList{"", " .", ".", "..", "last.", "space ", "/", "\\", "../out",
                                       "C:clip", "name:ads", "a|b", "a*b", "q?", "x\n", "con", "LPT2",
                                       "aux.more", "prn", "COM¹", "nul.tar", QString(252, u'x'), "Other"}) {
        CHECK(!Library::renameLocal(source, bad, target, shared, id).isEmpty());
        CHECK(target.isEmpty() && !shared && QFile::exists(source));
    }
    CHECK(!Library::renameLocal(source, "new", target, shared, Library::localIdentity(other)).isEmpty());
    CHECK(target.isEmpty() && QFile::exists(source));
    const auto native = Library::nativePath(source).toStdWString();
    HANDLE locked = CreateFileW(native.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(locked != INVALID_HANDLE_VALUE);
    const auto lockError = Library::renameLocal(source, "Locked", target, shared, id);
    CloseHandle(locked);
    CHECK(!lockError.isEmpty() && shared && target.isEmpty() && QFile::exists(source));
    CHECK(Library::renameLocal(source, "clip", target, shared, id).isEmpty());
    CHECK(!shared && target == temp.filePath("clip.MOV"));
    CHECK(QDir(temp.path()).entryList(QDir::Files).contains("clip.MOV"));
    CHECK(Library::localIdentity(target) == id);

    Library lib;
    int loads = 0;
    QObject::connect(&lib, &Library::play, [&](const QString&) { ++loads; });
    lib.browse(temp.path());
    CHECK(until([&]{ return !lib.scanning() && lib.count() == 2 && role(lib.files(),0) == "clip.MOV"; }));
    lib.activate(0);
    lib.refresh(); // 队列与浏览器此时为独立的快照。
    CHECK(until([&]{ return !lib.scanning() && lib.count() == 2; }));
    lib.setQuery("clip");
    CHECK(until([&]{ return lib.count() == 1; }));
    const auto prior = target;
    CHECK(Library::renameLocal(prior, u"镜头 🎞.02"_s, target, shared, id).isEmpty());
    CHECK(!QFile::exists(prior) && target == temp.filePath(u"镜头 🎞.02.MOV"_s));
    CHECK(Library::localIdentity(target) == id);
    lib.renamed(prior, target);
    CHECK(lib.current() == 0 && lib.currentPath() == target && lib.queueCount() == 2 && loads == 1);
    CHECK(role(lib.queue(), 0) == u"镜头 🎞.02.MOV"_s && role(lib.queue(), 0, "filePath") == target);
    CHECK(until([&]{ return lib.count() == 0; }));
    lib.setQuery(u"镜头"_s);
    CHECK(until([&]{ return lib.count() == 1 && role(lib.files(), 0, "filePath") == target; }));
    QFile a(target), b(other);
    CHECK(a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly));
    CHECK(a.readAll() == "source" && b.readAll() == "other");
    return true;
}

// 可选的合成数据集集成测试，参数依次为 flat、nested。
bool dataset(const QString& folder, bool recursive) {
    Library lib;
    lib.setRecursive(recursive);
    auto* f = lib.files();
    qint64 first = -1, elapsed = -1;
    bool early = false;
    QElapsedTimer t;
    QObject::connect(&lib, &Library::changed, [&] {
        if (first < 0 && lib.count()) first = t.elapsed();
        if (early || !lib.scanning()) return;
        for (int i = 0; i < lib.count(); ++i) {
            if (role(f,i).startsWith("CarmentaProbe ") && role(f,i).endsWith(".mp4")) {
                early = true;
                lib.activate(i);
                break;
            }
        }
    });
    t.start();
    lib.browse(QDir::fromNativeSeparators(QDir(folder).absolutePath()));
    CHECK(until([&]{ return !lib.scanning(); }, 15000));
    elapsed = t.elapsed();
    CHECK(early && lib.current() >= 0 && lib.queueCount() < 10000);
    int videos = 0;
    QSet<QString> paths;
    for (int i = 0; i < lib.count(); ++i) {
        QString name = role(f, i);
        if (!name.startsWith("CarmentaProbe ") || !name.endsWith(".mp4")) continue;
        ++videos;
        auto path = role(f,i,"filePath");
        paths.insert(path.toCaseFolded());
    }
    CHECK(videos == 10000 && paths.size() == 10000);
    lib.playAll();
    CHECK(lib.queueCount() == 10000);
    auto* q = lib.queue();
    for (int i = 0; i < 20; ++i) lib.step(1);
    CHECK(lib.current() == 20 && lib.currentPath() == role(q,20,"filePath"));
    lib.move(20, 9999);
    CHECK(lib.current() == 9999 && lib.currentPath() == role(q,9999,"filePath"));
    int target = -1;
    for (int i = 0; i < lib.queueCount(); ++i) {
        if (role(q,i,"filePath").size() > 260) { target = i; break; }
    }
    CHECK(target >= 0);
    CHECK(!Library::localFile(role(q,target,"filePath")).isEmpty());
    lib.moving(true);
    lib.request(target, true);
    lib.moving(false);
    CHECK(until([&]{ return !role(q,target,"thumb").isEmpty(); }, 5000));
    CHECK(!role(q,target,"resolutionText").isEmpty());
    CHECK(role(q,target,"durationText") != "--:--");
    std::printf("dataset recursive=%d first_batch_ms=%lld complete_ms=%lld videos=%d preview_path_chars=%lld\n",
                int(recursive), first, elapsed, videos, qint64(role(q,target,"filePath").size()));
    return true;
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (!suite() || !renameSuite()) return 1;
    for (int i = 1; i < argc; ++i)
        if (!dataset(app.arguments().at(i), i > 1)) return 1;
    std::printf("library_test passed (%d checks)\n", assertions);
    return 0;
}
