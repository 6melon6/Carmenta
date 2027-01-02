#include "Library.h"
#include <QAbstractListModel>
#include <QCache>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QRandomGenerator>
#include <QSemaphore>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QtCore/qt_windows.h>
#include <mpv/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <random>

namespace {
using namespace Qt::StringLiterals;
enum class Kind { Folder, Video, Subtitle, Reject };

Kind fileType(const QString& name) {
    const auto dot = name.lastIndexOf(u'.');
    if (dot < 0) return Kind::Reject;
    const auto ext = name.sliced(dot + 1).toLower();
    static const QSet<QString> videos = {
        u"mp4"_s, u"mkv"_s, u"mov"_s, u"webm"_s, u"avi"_s, u"ts"_s,
        u"mts"_s, u"m2ts"_s, u"flv"_s, u"wmv"_s, u"m4v"_s, u"mpg"_s,
        u"mpeg"_s, u"m2v"_s, u"3gp"_s, u"f4v"_s, u"ogv"_s, u"vob"_s,
        u"asf"_s, u"rmvb"_s, u"mxf"_s, u"hevc"_s, u"h264"_s, u"av1"_s
    };
    if (videos.contains(ext)) return Kind::Video;
    if (ext == "srt"_L1 || ext == "ass"_L1 || ext == "ssa"_L1 || ext == "vtt"_L1)
        return Kind::Subtitle;
    return Kind::Reject;
}

// 仅做词法处理。所有可能访问设备的操作都在工作线程运行。
QString absolutePath(QString path) {
    path.replace(u'\\', u'/');
    if (path.size() == 2 && path.endsWith(u':')) path.append(u'/');
    if (path.size() < 3 || path.size() > 32760 || path[1] != u':' || path[2] != u'/'
        || path.contains(QChar::Null) || path.indexOf(u':', 2) >= 0) return {};
    const auto drive = path[0].toUpper().unicode();
    if (drive < 'A' || drive > 'Z') return {};
    path[0] = QChar(drive);
    path = QDir::cleanPath(path);
    // 不接受会被普通 Win32 路径解析别名化的文件名。
    for (const auto part : QStringView(path).sliced(3).split(u'/', Qt::SkipEmptyParts)) {
        if (part.endsWith(u'.') || part.endsWith(u' ')) return {};
    }
    return path;
}

LPCWSTR wstr(const QString& text) { return reinterpret_cast<LPCWSTR>(text.utf16()); }

bool localDrive(const QString& root) {
    // 先查询 DOS 设备映射，避免在映射的远程盘上发起文件操作。
    wchar_t device[1024];
    if (!QueryDosDeviceW(wstr(root.left(2)), device, DWORD(std::size(device)))) return false;
    if (!QString::fromWCharArray(device).startsWith(u"\\Device\\HarddiskVolume"_s, Qt::CaseInsensitive))
        return false;
    const auto native = QDir::toNativeSeparators(root);
    const auto type = GetDriveTypeW(wstr(native));
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK;
}

constexpr DWORD excluded = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE
                         | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_DEVICE;

bool validate(const QString& path, bool directory) {
    if (path.size() < 3 || !localDrive(path.left(3))) return false;
    if (path.size() == 3) return directory;
    // 每一层都检查，不能仅检查末级文件本身。
    auto native = Library::nativePath(path);
    for (qsizetype i = 7; i <= native.size(); ++i) {
        if (i != native.size() && native[i] != u'\\') continue;
        const DWORD attr = GetFileAttributesW(wstr(native.left(i)));
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & excluded)) return false;
        if (bool(attr & FILE_ATTRIBUTE_DIRECTORY) != (directory || i < native.size())) return false;
    }
    return true;
}

using NativeFile = std::unique_ptr<void, decltype(&CloseHandle)>;
NativeFile openForIdentity(const QString& native, bool forRename, DWORD& error) {
    const auto h = CreateFileW(wstr(native), FILE_READ_ATTRIBUTES | (forRename ? DELETE : 0),
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    error = h == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    return NativeFile(h == INVALID_HANDLE_VALUE ? nullptr : h, CloseHandle);
}

QByteArray identity(HANDLE h) {
    BY_HANDLE_FILE_INFORMATION data{};
    if (!GetFileInformationByHandle(h, &data) || (data.dwFileAttributes & (excluded | FILE_ATTRIBUTE_DIRECTORY)))
        return {};
    const DWORD key[] = {data.dwVolumeSerialNumber, data.nFileIndexHigh, data.nFileIndexLow,
                         data.ftCreationTime.dwHighDateTime, data.ftCreationTime.dwLowDateTime};
    return QByteArray(reinterpret_cast<const char*>(key), sizeof key);
}

bool validStem(const QString& base) {
    if (base.trimmed().isEmpty() || base.endsWith(u'.') || base.endsWith(u' ') || !base.isValidUtf16())
        return false;
    for (const QChar c : base)
        if (c.unicode() < 32 || u"<>:\"/\\|?*"_s.contains(c)) return false;
    // Win32 保留名后接点和扩展名时仍为设备。部分上标数字也会被识别。
    const auto head = base.section(u'.', 0, 0).trimmed().toUpper();
    static const QSet<QString> reserved = {u"CON"_s, u"PRN"_s, u"AUX"_s, u"NUL"_s,
                                         u"CONIN$"_s, u"CONOUT$"_s, u"CLOCK$"_s};
    if (reserved.contains(head)) return false;
    return !(head.size() == 4 && (head.startsWith(u"COM"_s) || head.startsWith(u"LPT"_s))
             && u"0123456789¹²³"_s.contains(head.at(3)));
}

QString renameError(DWORD error, bool& sharing) {
    sharing = error == ERROR_SHARING_VIOLATION;
    if (sharing) return u"文件正被占用，请稍后重试"_s;
    if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS) return u"同名文件已存在，请换个名称"_s;
    if (error == ERROR_ACCESS_DENIED || error == ERROR_WRITE_PROTECT) return u"没有重命名权限或磁盘只读"_s;
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return u"文件已移动或不存在"_s;
    return u"重命名失败，请检查文件名和文件夹权限"_s;
}

QString formatTime(qint64 ms) {
    if (ms < 0) return u"--:--"_s;
    const auto seconds = ms / 1000, minutes = seconds / 60, hours = minutes / 60;
    const auto mmss = u"%1:%2"_s.arg(minutes % 60, 2, 10, QChar(u'0')).arg(seconds % 60, 2, 10, QChar(u'0'));
    return hours ? QString::number(hours) + u':' + mmss : mmss;
}

QString formatBytes(quint64 bytes) {
    constexpr auto mib = 1024.0 * 1024;
    if (bytes >= 1024 * mib) return QString::number(bytes / (1024 * mib), 'f', 2) + " GB"_L1;
    if (bytes >= mib) return QString::number(bytes / mib, 'f', 1) + " MB"_L1;
    return QString::number((bytes + 1023) / 1024) + " KB"_L1;
}

struct Entry {
    // 扫描器构造后不再修改的字段
    inline static std::atomic<quint64> counter{0};
    const quint64 id = ++counter;
    Entry() = default;
    Entry(const Entry& old, const QString& target)
        : id(old.id), name(target.section(u'/', -1)), path(target), kind(old.kind), bytes(old.bytes),
          ticks(old.ticks), duration(old.duration.load()), resolution(old.resolution) {}
    QString name, path;
    Kind kind = Kind::Video;
    quint64 bytes = 0, ticks = 0;
    // 排序任务仅在生成快照时读取此原子值，比较器不用可变数据
    std::atomic<qint64> duration{-1};
    // 下列字段只在模型线程访问
    QString resolution;
    bool previewFailed = false;
    int inFiles = -1, inQueue = -1;
};
using Row = std::shared_ptr<Entry>;
using Rows = QVector<Row>;

struct Scan {
    std::atomic<bool> cancelled{false};
    QSemaphore room{3};
};
using Job = std::shared_ptr<Scan>;

// 通过回调投递有界批次。首次尽快显示，之后用大块传送，避免发出上万个事件。
template<class Publish>
void enumerate(const QString& folder, bool recursive, const Job& job, Publish publish) {
    Rows page;
    int skipped = 0;
    if (folder.isEmpty()) {
        auto mask = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if (!(mask & (1u << i))) continue;
            const auto path = QChar(ushort('A' + i)) + u":/"_s;
            if (!localDrive(path)) continue;
            auto e = std::make_shared<Entry>();
            e->path = path;
            e->name = u"本地磁盘 (%1)"_s.arg(path.left(2));
            e->kind = Kind::Folder;
            page.append(std::move(e));
        }
        publish(std::move(page), true, 0);
        return;
    }
    if (!validate(folder, true)) {
        publish({}, true, 1);
        return;
    }
    int limit = 48;
    QElapsedTimer slice;
    slice.start();
    std::deque<QString> pending{folder};
    QSet<QString> seen;
    seen.insert(folder.toCaseFolded());
    while (!pending.empty() && !job->cancelled) {
        auto base = std::move(pending.front());
        pending.pop_front();
        if (base != folder && !validate(base, true)) {
            ++skipped;
            continue;
        }
        if (!base.endsWith(u'/')) base += u'/';
        const auto glob = Library::nativePath(base + u'*');
        WIN32_FIND_DATAW fd{};
        HANDLE find = FindFirstFileExW(wstr(glob), FindExInfoBasic, &fd,
                                      FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (find == INVALID_HANDLE_VALUE) {
            if (GetLastError() != ERROR_FILE_NOT_FOUND) ++skipped;
            continue;
        }
        do {
            if (job->cancelled) break;
            if (fd.dwFileAttributes & excluded) continue;
            const auto name = QString::fromWCharArray(fd.cFileName);
            if (name == "."_L1 || name == ".."_L1 || name.endsWith(u'.') || name.endsWith(u' ')) continue;
            const auto kind = fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? Kind::Folder : fileType(name);
            if (kind == Kind::Reject) continue;
            auto path = base + name;
            auto key = path.toCaseFolded();
            if (seen.contains(key)) continue;
            seen.insert(std::move(key));
            if (kind == Kind::Folder && recursive) {
                pending.push_back(path);
                // 递归时仍允许从浏览器进入直接子目录。
                if (base.size() > folder.size() + 1) continue;
            }
            auto e = std::make_shared<Entry>();
            e->name = name;
            e->path = std::move(path);
            e->kind = kind;
            e->bytes = (quint64(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
            e->ticks = (quint64(fd.ftLastWriteTime.dwHighDateTime) << 32) | fd.ftLastWriteTime.dwLowDateTime;
            page.append(std::move(e));
            if (page.size() >= limit || slice.elapsed() >= 32) {
                publish(std::move(page), false, 0);
                limit = 768;
                page = {};
                slice.restart();
            }
        } while (FindNextFileW(find, &fd));
        if (!job->cancelled && GetLastError() != ERROR_NO_MORE_FILES) ++skipped;
        FindClose(find);
    }
    if (!job->cancelled) publish(std::move(page), true, skipped);
}

int natural(const QString& a, const QString& b) {
    const int result = CompareStringEx(LOCALE_NAME_USER_DEFAULT, SORT_DIGITSASNUMBERS | NORM_IGNORECASE,
                                      wstr(a), int(a.size()), wstr(b), int(b.size()), nullptr, nullptr, 0);
    return result ? result - CSTR_EQUAL : QString::compare(a, b, Qt::CaseInsensitive);
}

struct Sort { int key = 0; bool desc = false; };
Rows project(const Rows& input, const QString& query, Sort sort, bool captions = false) {
    struct Item { Row row; qint64 duration; };
    QVector<Item> view;
    view.reserve(input.size());
    for (const auto& r : input) {
        if (captions && r->kind == Kind::Video) continue;
        if (query.isEmpty() || r->name.contains(query, Qt::CaseInsensitive))
            view.append(Item{r, r->duration.load()});
    }
    std::stable_sort(view.begin(), view.end(), [sort](const Item& a, const Item& b) {
        const auto& x = *a.row;
        const auto& y = *b.row;
        if (x.kind != y.kind) return x.kind < y.kind;
        if (x.kind != Kind::Folder) {
            if (sort.key == 1 && x.ticks != y.ticks)
                return sort.desc ? x.ticks > y.ticks : x.ticks < y.ticks;
            if (sort.key == 2 && x.bytes != y.bytes)
                return sort.desc ? x.bytes > y.bytes : x.bytes < y.bytes;
            if (sort.key == 3) {
                if ((a.duration < 0) != (b.duration < 0)) return a.duration >= 0;
                if (a.duration < 0) return false; // 未知时长固定在末尾，保留相对顺序。
                if (a.duration != b.duration) return sort.desc ? a.duration > b.duration : a.duration < b.duration;
            }
        }
        int cmp = natural(x.name, y.name);
        if (!cmp) cmp = QString::compare(x.path, y.path, Qt::CaseInsensitive);
        return sort.key == 0 && sort.desc ? cmp > 0 : cmp < 0;
    });
    Rows out;
    out.reserve(view.size());
    for (auto& item : view) out.append(std::move(item.row));
    return out;
}

struct Cache {
    QMutex mutex;
    QCache<quint64, QImage> images{16 * 1024 * 1024};
    void put(quint64 id, const QImage& image) {
        QMutexLocker lock(&mutex);
        images.insert(id, new QImage(image), image.sizeInBytes());
    }
    QImage get(quint64 id) {
        QMutexLocker lock(&mutex);
        auto* p = images.object(id);
        return p ? *p : QImage();
    }
};
using CachePtr = std::shared_ptr<Cache>;

class Thumbnails final : public QQuickImageProvider {
    CachePtr cache;
public:
    explicit Thumbnails(CachePtr c) : QQuickImageProvider(Image), cache(std::move(c)) {}
    QImage requestImage(const QString& id, QSize* size, const QSize&) override {
        auto image = cache->get(id.toULongLong());
        if (size) *size = image.size();
        return image;
    }
};

class MediaModel final : public QAbstractListModel {
    CachePtr cache;
    int Entry::*slot;
    Rows rows;
    void mark(int start, int end) {
        const auto& list = std::as_const(rows);
        for (int i = start; i < end; ++i) list[i].get()->*slot = i;
    }
public:
    enum Role { Name = Qt::UserRole + 1, Path, IsDir, IsSubtitle, Duration, Size, Thumb, Modified, Resolution };
    MediaModel(CachePtr c, int Entry::*which) : cache(std::move(c)), slot(which) {}
    QHash<int, QByteArray> roleNames() const override {
        return {{Name,"fileName"}, {Path,"filePath"}, {IsDir,"isDir"}, {IsSubtitle,"isSubtitle"},
                {Duration,"durationText"}, {Size,"sizeText"}, {Thumb,"thumb"}, {Modified,"modifiedText"},
                {Resolution,"resolutionText"}};
    }
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(rows.size()); }
    const Rows& items() const { return rows; }
    Row at(int row) const { return rows.value(row); }
    QVariant data(const QModelIndex& idx, int role) const override {
        auto r = at(idx.row());
        if (!r || !idx.isValid()) return {};
        switch (role) {
        case Qt::DisplayRole:
        case Name: return r->name;
        case Path: return r->path;
        case IsDir: return r->kind == Kind::Folder;
        case IsSubtitle: return r->kind == Kind::Subtitle;
        case Duration: return r->kind == Kind::Video ? formatTime(r->duration.load()) : QString();
        case Size: return r->kind == Kind::Folder ? QString() : formatBytes(r->bytes);
        case Modified: return r->ticks ? QDateTime::fromMSecsSinceEpoch(qint64(r->ticks / 10000) - 11644473600000LL)
                                    .toString(u"yyyy-MM-dd HH:mm"_s) : QString();
        case Resolution: return r->resolution;
        case Thumb: return cache->get(r->id).isNull() ? QString() : u"image://preview/"_s + QString::number(r->id);
        default: return {};
        }
    }
    void replace(Rows values) {
        if (values == rows) return;
        beginResetModel();
        for (const auto& e : std::as_const(rows)) e.get()->*slot = -1;
        rows = std::move(values);
        mark(0, rowCount());
        endResetModel();
    }
    void append(const Rows& more) {
        if (more.isEmpty()) return;
        const int start = rowCount();
        beginInsertRows({}, start, start + int(more.size()) - 1);
        rows.append(more);
        mark(start, rowCount());
        endInsertRows();
    }
    void reposition(int from, int to) {
        if (from == to || !at(from) || !at(to)) return;
        beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
        rows.move(from, to);
        mark(qMin(from, to), qMax(from, to) + 1);
        endMoveRows();
    }
    void erase(int row) {
        beginRemoveRows({}, row, row);
        rows[row].get()->*slot = -1;
        rows.removeAt(row);
        mark(row, rowCount());
        endRemoveRows();
    }
    void update(const Row& e) {
        int pos = e.get()->*slot;
        if (pos < 0 || at(pos) != e) return;
        const auto idx = index(pos);
        emit dataChanged(idx, idx, {Duration, Thumb, Resolution});
    }
    void relabel(const Row& old, const Row& replacement) {
        int pos = old.get()->*slot;
        if (pos < 0 || at(pos) != old) return;
        old.get()->*slot = -1;
        rows[pos] = replacement;
        replacement.get()->*slot = pos;
        emit dataChanged(index(pos), index(pos), {Qt::DisplayRole, Name, Path});
    }
};

struct Preview {
    Row row;
    QImage image;
    qint64 duration = -1;
    QString resolution;
};

// 截图直接由 libmpv 返回内存，不编码 PNG，也不使用系统文件预览。
QImage imageFromNode(const mpv_node& node) {
    if (node.format != MPV_FORMAT_NODE_MAP || !node.u.list) return {};
    qint64 w = 0, h = 0, stride = 0;
    const mpv_byte_array* bytes = nullptr;
    QByteArray fmt;
    const auto& list = *node.u.list;
    for (int i = 0; i < list.num; ++i) {
        const QByteArrayView key(list.keys[i]);
        const auto& v = list.values[i];
        if (key == "w" && v.format == MPV_FORMAT_INT64) w = v.u.int64;
        if (key == "h" && v.format == MPV_FORMAT_INT64) h = v.u.int64;
        if (key == "stride" && v.format == MPV_FORMAT_INT64) stride = v.u.int64;
        if (key == "format" && v.format == MPV_FORMAT_STRING) fmt = v.u.string;
        if (key == "data" && v.format == MPV_FORMAT_BYTE_ARRAY) bytes = v.u.ba;
    }
    if (!bytes || !bytes->data || w <= 0 || h <= 0 || w > 512 || h > 512 ||
        stride < w * 4 || stride > 8192 || quint64(stride * h) > bytes->size) return {};
    if (fmt != "bgr0" && fmt != "bgra" && fmt != "rgba" && fmt != "rgb0") return {};
    auto src = static_cast<const uchar*>(bytes->data);
    QImage image(int(w), int(h), QImage::Format_RGB32);
    const bool rgb = fmt.startsWith('r');
    for (int y = 0; y < h; ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const auto* p = src + stride * y + 4*x;
            line[x] = qRgb(p[rgb ? 0 : 2], p[1], p[rgb ? 2 : 0]);
        }
    }
    return image;
}

Preview preview(const Row& row, const Job& job) {
    Preview result{row};
    const auto file = Library::localFile(row->path);
    if (file.isEmpty() || job->cancelled) return result;
    using Handle = std::unique_ptr<mpv_handle, decltype(&mpv_terminate_destroy)>;
    Handle handle(mpv_create(), mpv_terminate_destroy);
    auto* m = handle.get();
    if (!m) return result;
    // 单路低优先级、单线程解码，只抽一帧。禁用附加轨、配置、脚本及远程引用。
    static const char* options[][2] = {
        {"config","no"}, {"load-scripts","no"}, {"ytdl","no"}, {"osc","no"},
        {"access-references","no"}, {"load-unsafe-playlists","no"}, {"autoload-files","no"},
        {"demuxer","lavf"}, {"demuxer-lavf-o","protocol_whitelist=[none]"},
        {"sub-auto","no"}, {"audio-file-auto","no"}, {"cover-art-auto","no"},
        {"input-default-bindings","no"}, {"input-vo-keyboard","no"}, {"input-terminal","no"},
        {"terminal","no"}, {"osd-level","0"}, {"save-position-on-quit","no"},
        {"resume-playback","no"}, {"cache","no"}, {"demuxer-max-bytes","1MiB"},
        {"demuxer-max-back-bytes","0"}, {"demuxer-readahead-secs","0"},
        {"vo","null"}, {"hwdec","no"}, {"vd-lavc-threads","1"}, {"vd-lavc-o","max_pixels=35500000"},
        {"audio","no"}, {"sid","no"}, {"pause","yes"}, {"hr-seek","no"}, {"start","10%"},
        {"vf","scale=256:144:force_original_aspect_ratio=decrease:threads=1"}
    };
    for (const auto& option : options)
        if (mpv_set_option_string(m, option[0], option[1]) < 0) return result;
    if (mpv_initialize(m) < 0) return result;
    const auto native = Library::nativePath(file).toUtf8();
    const char* args[] = {"loadfile", native.constData(), "replace", nullptr};
    if (mpv_command_async(m, 1, args) < 0) return result;
    QElapsedTimer timer;
    timer.start();
    const int deadline = row->bytes >= (1ULL << 30) ? 5000 : 2000;
    while (!job->cancelled && timer.elapsed() < deadline) {
        const auto* event = mpv_wait_event(m, 0.075);
        if (event->event_id == MPV_EVENT_END_FILE || event->event_id == MPV_EVENT_SHUTDOWN ||
            (event->event_id == MPV_EVENT_COMMAND_REPLY && event->error < 0)) break;
        if (event->event_id != MPV_EVENT_PLAYBACK_RESTART) continue;
        double seconds = 0;
        int64_t w = 0, h = 0;
        if (mpv_get_property(m, "duration", MPV_FORMAT_DOUBLE, &seconds) >= 0 &&
            std::isfinite(seconds) && seconds > 0 && seconds < 1e12)
            result.duration = qRound64(seconds * 1000);
        if (mpv_get_property(m, "width", MPV_FORMAT_INT64, &w) >= 0 &&
            mpv_get_property(m, "height", MPV_FORMAT_INT64, &h) >= 0)
            result.resolution = u"%1 × %2"_s.arg(w).arg(h);
        mpv_node screenshot{};
        const char* capture[] = {"screenshot-raw", "video", nullptr};
        if (mpv_command_ret(m, capture, &screenshot) >= 0) {
            result.image = imageFromNode(screenshot);
            mpv_free_node_contents(&screenshot);
        }
        break;
    }
    return result;
}
} // namespace

QString Library::nativePath(const QString& path) {
    return path.isEmpty() ? QString() : u"\\\\?\\"_s + QDir::toNativeSeparators(path);
}

QString Library::localFile(const QString& input, bool subtitle) {
    auto path = absolutePath(input);
    if (fileType(path) != (subtitle ? Kind::Subtitle : Kind::Video)) return {};
    return validate(path, false) ? path : QString();
}

QByteArray Library::localIdentity(const QString& cleanAbsolutePath) {
    if (cleanAbsolutePath.isEmpty()) return {};
    DWORD error;
    auto handle = openForIdentity(nativePath(cleanAbsolutePath), false, error);
    return handle ? identity(handle.get()) : QByteArray();
}

QString Library::renameLocal(const QString& oldPath, const QString& base, QString& newPath,
                             bool& sharing, const QByteArray& expectedIdentity) {
    sharing = false;
    newPath.clear();
    const auto source = localFile(oldPath);
    if (source.isEmpty()) return u"视频不可用，请检查文件是否已移动"_s;
    const auto directory = source.left(source.lastIndexOf(u'/') + 1);
    const auto extension = source.sliced(source.lastIndexOf(u'.'));
    const auto target = directory + base + extension;
    if (target == source) { newPath = target; return {}; }
    if (!validStem(base)) return u"请使用有效文件名，不能包含路径或以空格、点结尾"_s;
    if (base.size() + extension.size() > 255 || target.size() > 32760) return u"文件名或路径过长"_s;
    const auto native = nativePath(source);
    const auto dest = nativePath(target);
    if (source.compare(target, Qt::CaseInsensitive) && GetFileAttributesW(wstr(dest)) != INVALID_FILE_ATTRIBUTES)
        return renameError(ERROR_ALREADY_EXISTS, sharing);

    DWORD error;
    auto handle = openForIdentity(native, true, error);
    if (!handle) return renameError(error, sharing);
    const auto key = identity(handle.get());
    if (key.isEmpty() || (!expectedIdentity.isEmpty() && key != expectedIdentity))
        return u"文件已变更，请重新打开视频"_s;
    // 校验实际打开的路径，防止父目录变更后改到其他文件。
    QString actual(native.size() + 1, Qt::Uninitialized);
    const DWORD size = GetFinalPathNameByHandleW(handle.get(), reinterpret_cast<LPWSTR>(actual.data()),
                                                 DWORD(actual.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (size != native.size() || actual.left(size).compare(native, Qt::CaseInsensitive) != 0)
        return u"文件路径已变更，请重新打开视频"_s;

    // 仅改当前句柄指向的目录项。系统在改名时原子检查目标，禁止替换、跨目录和复制。
    const DWORD bytes = DWORD(dest.size() * sizeof(wchar_t));
    const DWORD length = DWORD(sizeof(FILE_RENAME_INFO)) + bytes;
    auto storage = std::make_unique<unsigned char[]>(length);
    auto* info = reinterpret_cast<FILE_RENAME_INFO*>(storage.get());
    info->ReplaceIfExists = FALSE;
    info->FileNameLength = bytes;
    std::memcpy(info->FileName, wstr(dest), bytes);
    if (!SetFileInformationByHandle(handle.get(), FileRenameInfo, info, length))
        return renameError(GetLastError(), sharing);
    newPath = target;
    return {};
}

struct Library::Impl {
    Library* q;
    CachePtr cache = std::make_shared<Cache>();
    MediaModel files{cache, &Entry::inFiles};
    MediaModel queue{cache, &Entry::inQueue};
    Rows all;
    Row playing;
    int gap = 0, loop = 0;
    QString folder, query;
    QStringList history;
    Sort fileSort;
    bool recursive = false, scanning = false, captions = false;
    quint64 viewRevision = 0, queueRevision = 0;
    QThreadPool scanPool, viewPool, queuePool, previewPool;
    QTimer filterDelay, previewDelay, previewFlush;
    Job scan, thumbnail;
    // 仅模型线程使用。正在扫描时，已枚举但尚未显示的批次可能仍含旧名。
    QHash<QString, QString> scanAliases;
    QSet<QString> scanSeen;
    Rows wanted;
    Row active;
    bool fast = false;
    QVector<Preview> finished;

    explicit Impl(Library* library) : q(library) {
        for (auto* pool : {&scanPool, &viewPool, &queuePool, &previewPool}) {
            pool->setMaxThreadCount(1);
            pool->setExpiryTimeout(4000);
        }
        previewPool.setThreadPriority(QThread::LowPriority);
        for (auto* t : {&filterDelay, &previewDelay, &previewFlush}) t->setSingleShot(true);
        QObject::connect(&filterDelay, &QTimer::timeout, q, [this] { rebuild(); });
        QObject::connect(&previewDelay, &QTimer::timeout, q, [this] { dispatch(); });
        QObject::connect(&previewFlush, &QTimer::timeout, q, [this] { merge(); });
    }

    ~Impl() {
        if (scan) scan->cancelled = true;
        if (thumbnail) thumbnail->cancelled = true;
        // 仅在销毁时回收线程，运行时更换目录、搜索和拖动不等待旧任务。
        for (auto* pool : {&scanPool, &viewPool, &queuePool, &previewPool}) {
            pool->clear();
            pool->waitForDone();
        }
    }

    template<class Callback> void post(Callback&& fn) {
        QMetaObject::invokeMethod(q, std::forward<Callback>(fn), Qt::QueuedConnection);
    }

    void resetPreviews() {
        if (thumbnail) thumbnail->cancelled = true;
        wanted.clear();
        previewDelay.stop();
    }

    void open(QString path, bool record) {
        if (scan) scan->cancelled = true;
        scanPool.clear();
        resetPreviews();
        ++viewRevision;
        filterDelay.stop();
        viewPool.clear();
        if (folder != path) {
            if (record) {
                if (history.size() >= 64) history.removeFirst();
                history.append(folder);
            }
            folder = std::move(path);
            query.clear();
        }
        all.clear();
        scanAliases.clear();
        scanSeen.clear();
        files.replace({});
        scanning = true;
        scan = std::make_shared<Scan>();
        emit q->changed();
        scanPool.start([this, job = scan, root = folder, deep = recursive] {
            enumerate(root, deep, job, [this, job](Rows batch, bool last, int skipped) {
                while (!job->cancelled) {
                    if (!job->room.tryAcquire(1, 25)) continue;
                    post([this, job, batch = std::move(batch), last, skipped]() mutable {
                        job->room.release();
                        if (job->cancelled || job != scan) return;
                        if (!scanAliases.isEmpty()) {
                            for (auto& row : batch) {
                                const auto target = scanAliases.value(row->path.toCaseFolded());
                                if (target.isEmpty()) continue;
                                if (scanSeen.contains(target)) { row.reset(); continue; }
                                scanSeen.insert(target);
                                if (row->path != target) row = std::make_shared<Entry>(*row, target);
                            }
                            batch.removeAll(Row{});
                        }
                        all.append(batch);
                        if (query.isEmpty() && !captions) files.append(batch);
                        else if (!filterDelay.isActive()) filterDelay.start(80);
                        if (last) {
                            scanning = false;
                            scanAliases.clear();
                            scanSeen.clear();
                            if (skipped) emit q->notice(u"已跳过 %1 个无法访问的文件夹"_s.arg(skipped));
                            filterDelay.stop();
                            rebuild();
                        }
                        emit q->changed();
                    });
                    break;
                }
            });
        });
    }

    void rebuild() {
        const auto token = ++viewRevision;
        viewPool.clear();
        viewPool.start([this, token, snapshot = all, needle = query.trimmed(), order = fileSort, subs = captions] {
            auto list = project(snapshot, needle, order, subs);
            post([this, token, n = snapshot.size(), list = std::move(list)]() mutable {
                if (token != viewRevision) return;
                if (query.isEmpty() && !captions && n < all.size()) list.append(all.sliced(n));
                files.replace(std::move(list));
                emit q->changed();
                if (n < all.size() && !filterDelay.isActive()) filterDelay.start(100);
            });
        });
    }

    void queueEdited() {
        ++queueRevision;
        queuePool.clear();
        emit q->changed();
    }

    void reorder(Sort order, bool random) {
        if (queue.rowCount() < 2) return;
        const auto token = ++queueRevision;
        queuePool.clear();
        queuePool.start([this, token, order, random, list = queue.items()]() mutable {
            if (random) {
                const auto old = list;
                std::mt19937 generator(QRandomGenerator::global()->generate());
                std::shuffle(list.begin(), list.end(), generator);
                if (old == list) list.swapItemsAt(0, 1);
            } else {
                list = project(list, {}, order);
            }
            post([this, token, list = std::move(list)]() mutable {
                if (queueRevision != token) return;
                queue.replace(std::move(list));
                emit q->changed();
            });
        });
    }

    void start(const Row& target) {
        // 激活生成当时可见视频的快照。后续搜索、扫描、排序都不暗中改变队列。
        Rows list;
        list.reserve(files.rowCount());
        for (const auto& item : files.items())
            if (item->kind == Kind::Video) list.append(item);
        if (list.isEmpty()) { emit q->notice(u"当前列表中没有视频"_s); return; }
        playing = target ? target : list.first();
        gap = 0;
        ++queueRevision;
        queuePool.clear();
        queue.replace(std::move(list));
        emit q->changed();
        emit q->play(playing->path);
    }

    int neighbor(int delta) const {
        if (queue.rowCount() == 0 || (delta != -1 && delta != 1)) return -1;
        const int current = playing ? playing->inQueue : -1;
        int row = current < 0 ? gap + (delta < 0 ? -1 : 0) : current + delta;
        if (loop == 1) row = (row + queue.rowCount()) % queue.rowCount();
        return row >= 0 && row < queue.rowCount() ? row : -1;
    }

    void want(const Row& row) {
        if (!row || row->kind != Kind::Video || row->previewFailed ||
            !cache->get(row->id).isNull() || (row == active && thumbnail && !thumbnail->cancelled)) return;
        wanted.removeOne(row);
        const int limit = fast ? 24 : 48;
        while (wanted.size() >= limit) wanted.removeFirst();
        wanted.append(row);
        if (!fast && !active && !previewDelay.isActive()) previewDelay.start(22);
    }

    void dispatch() {
        if (active || fast) return;
        while (!wanted.isEmpty()) {
            auto row = wanted.takeLast();
            if (row->previewFailed || (row->inFiles < 0 && row->inQueue < 0) || !cache->get(row->id).isNull()) continue;
            active = row;
            thumbnail = std::make_shared<Scan>();
            previewPool.start([this, job = thumbnail, row] {
                auto result = preview(row, job);
                post([this, job, result = std::move(result)]() mutable {
                    active.reset();
                    if (!job->cancelled) {
                        finished.append(std::move(result));
                        if (!previewFlush.isActive()) previewFlush.start(42);
                    }
                    dispatch();
                });
            });
            break;
        }
    }

    void merge() {
        for (const auto& item : std::as_const(finished)) {
            const auto& row = item.row;
            if (row->inFiles < 0 && row->inQueue < 0) continue;
            row->resolution = item.resolution;
            row->duration = item.duration;
            row->previewFailed = item.image.isNull();
            if (!item.image.isNull()) cache->put(row->id, item.image);
            files.update(row);
            queue.update(row);
        }
        finished.clear();
    }
};

Library::Library(QObject* parent) : QObject(parent), d(std::make_unique<Impl>(this)) {}
Library::~Library() = default;

void Library::install(QQmlEngine* engine) {
    engine->addImageProvider(u"preview"_s, new Thumbnails(d->cache));
    d->open({}, false);
}
QAbstractItemModel* Library::files() const { return &d->files; }
QAbstractItemModel* Library::queue() const { return &d->queue; }
QString Library::folder() const { return d->folder; }
QString Library::query() const { return d->query; }
bool Library::recursive() const { return d->recursive; }
bool Library::scanning() const { return d->scanning; }
bool Library::canBack() const { return !d->history.isEmpty(); }
int Library::count() const { return d->files.rowCount(); }
int Library::queueCount() const { return d->queue.rowCount(); }
int Library::current() const { return d->playing ? d->playing->inQueue : -1; }
QString Library::currentPath() const { return d->playing ? d->playing->path : QString(); }
int Library::loop() const { return d->loop; }

void Library::renamed(const QString& oldPath, const QString& newPath) {
    if (oldPath == newPath || newPath.isEmpty()) return;
    // 排序和缩略图工作线程可能正在读取旧项。用相同预览 ID 的新快照替换，
    // 即使浏览器刷新后与播放队列各自持有不同的项，也能一并更新。
    QHash<quint64, Row> replacements;
    auto replace = [&](Row& row) {
        if (!row || row->path == newPath || row->path.compare(oldPath, Qt::CaseInsensitive)) return;
        auto& next = replacements[row->id];
        if (!next) next = std::make_shared<Entry>(*row, newPath);
        row = next;
    };
    replace(d->playing);
    bool inFolder = false;
    for (int i = 0; i < d->all.size(); ++i) {
        const auto& row = d->all.at(i);
        if (!row->path.compare(oldPath, Qt::CaseInsensitive)) {
            replace(d->all[i]);
            inFolder = true;
        }
    }
    if (d->scanning) {
        for (auto& path : d->scanAliases)
            if (!path.compare(oldPath, Qt::CaseInsensitive)) path = newPath;
        d->scanAliases.insert(oldPath.toCaseFolded(), newPath);
        d->scanAliases.insert(newPath.toCaseFolded(), newPath);
        if (d->scanSeen.remove(oldPath) || inFolder) d->scanSeen.insert(newPath);
    }
    for (auto& row : d->wanted) replace(row);
    for (auto* model : {&d->queue, &d->files}) {
        for (int i = 0; i < model->rowCount(); ++i) {
            auto old = model->at(i);
            auto next = old;
            replace(next);
            if (next != old) model->relabel(old, next);
        }
    }
    if (d->active && replacements.contains(d->active->id)) {
        d->thumbnail->cancelled = true;
        d->want(replacements.value(d->active->id));
    }
    if (inFolder) {
        d->filterDelay.stop();
        d->rebuild();
    }
    d->queueEdited();
}

void Library::setQuery(const QString& text) {
    if (text == d->query) return;
    d->query = text;
    ++d->viewRevision;
    d->filterDelay.start(45);
    emit changed();
}
void Library::setRecursive(bool enabled) {
    if (d->recursive == enabled) return;
    d->recursive = enabled;
    if (!folder().isEmpty()) refresh();
    else emit changed();
}
void Library::setLoop(int mode) {
    if (mode < 0 || mode > 2 || mode == d->loop) return;
    d->loop = mode;
    emit changed();
}
void Library::browse(const QString& input) {
    auto path = absolutePath(input);
    if (path.isEmpty() && !input.isEmpty()) { emit notice(u"请选择本地磁盘上的文件夹"_s); return; }
    d->open(std::move(path), true);
}
void Library::back() {
    if (canBack()) d->open(d->history.takeLast(), false);
}
void Library::up() {
    auto path = folder();
    if (path.isEmpty()) return;
    browse(path.size() <= 3 ? QString() : path.left(qMax<qsizetype>(3, path.lastIndexOf(u'/'))));
}
void Library::refresh() { d->open(folder(), false); }
void Library::cancel() {
    if (!d->scanning) return;
    d->scan->cancelled = true;
    d->scanning = false;
    d->scanAliases.clear();
    d->scanSeen.clear();
    d->rebuild();
    emit changed();
}
void Library::stopSelection() {
    d->playing.reset();
    d->gap = 0;
    emit changed();
}
void Library::subtitleMode(bool enabled) {
    if (d->captions == enabled) return;
    d->captions = enabled;
    d->filterDelay.stop();
    d->rebuild();
}
void Library::activate(int row) {
    auto item = d->files.at(row);
    if (!item) return;
    if (item->kind == Kind::Folder) browse(item->path);
    else if (item->kind == Kind::Subtitle) emit subtitle(item->path);
    else if (!d->captions) d->start(item);
}
void Library::enqueue(int row) {
    if (d->captions) return;
    auto item = d->files.at(row);
    if (!item || item->kind != Kind::Video) return;
    for (const auto& other : d->queue.items()) {
        if (item->path.compare(other->path, Qt::CaseInsensitive) == 0) {
            emit notice(u"已在播放队列中"_s);
            return;
        }
    }
    if (current() < 0 && currentPath().compare(item->path, Qt::CaseInsensitive) == 0) d->playing = item;
    d->queue.append({item});
    d->queueEdited();
    emit notice(u"已加入播放队列"_s);
}
void Library::playAll() { if (!d->captions) d->start({}); }
void Library::playRow(int row) {
    auto item = d->queue.at(row);
    if (!item) return;
    d->playing = item;
    emit changed();
    emit play(item->path);
}
bool Library::hasStep(int delta) const { return d->neighbor(delta) >= 0; }
void Library::step(int delta) { playRow(d->neighbor(delta)); }
void Library::move(int from, int to) {
    if (!d->queue.at(from) || !d->queue.at(to) || from == to) return;
    d->queue.reposition(from, to);
    d->queueEdited();
}
void Library::playNext(int row) {
    if (!d->queue.at(row) || row == current()) return;
    if (current() >= 0) move(row, row < current() ? current() : current() + 1);
    else {
        if (row < d->gap) --d->gap;
        if (row == d->gap) emit changed();
        else move(row, d->gap);
    }
    emit notice(u"已设为下一项"_s);
}
void Library::remove(int row) {
    if (!d->queue.at(row)) return;
    const auto old = current();
    if (row == old) d->gap = row;
    else if (old == -1 && row < d->gap) --d->gap;
    d->queue.erase(row);
    d->queueEdited();
    if (row == old) emit notice(u"当前视频将继续播放"_s);
}
void Library::clear() {
    d->gap = 0;
    d->queue.replace({});
    d->queueEdited();
}
void Library::shuffle() { d->reorder({}, true); }
void Library::sortFiles(int key, bool desc) {
    d->fileSort = {qBound(0, key, 3), desc};
    d->filterDelay.stop();
    d->rebuild();
}
void Library::sortQueue(int key, bool desc) { d->reorder({qBound(0, key, 3), desc}, false); }
void Library::request(int row, bool inQueue) {
    d->want(inQueue ? d->queue.at(row) : d->files.at(row));
}
void Library::moving(bool fast) {
    if (d->fast == fast) return;
    d->fast = fast;
    if (fast) {
        if (d->thumbnail) d->thumbnail->cancelled = true;
        if (d->active) d->want(d->active);
        d->previewDelay.stop();
    } else {
        d->previewDelay.start(45);
    }
}
