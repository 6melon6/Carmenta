#pragma once

#include <QAbstractItemModel>
#include <QByteArray>
#include <QObject>
#include <QString>
#include <memory>

class QQmlEngine;

// 文件视图是目录的投影。队列拥有独立的顺序和游标，二者都不持久化。
class Library final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* files READ files CONSTANT)
    Q_PROPERTY(QAbstractItemModel* queue READ queue CONSTANT)
    Q_PROPERTY(QString folder READ folder NOTIFY changed)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY changed)
    Q_PROPERTY(bool recursive READ recursive WRITE setRecursive NOTIFY changed)
    Q_PROPERTY(bool scanning READ scanning NOTIFY changed)
    Q_PROPERTY(bool canBack READ canBack NOTIFY changed)
    Q_PROPERTY(bool canPrevious READ canPrevious NOTIFY changed)
    Q_PROPERTY(bool canNext READ canNext NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int queueCount READ queueCount NOTIFY changed)
    Q_PROPERTY(int current READ current NOTIFY changed)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY changed)
    Q_PROPERTY(int loop READ loop WRITE setLoop NOTIFY changed)

public:
    explicit Library(QObject* parent = nullptr);
    ~Library() override;
    void install(QQmlEngine* engine);

    // 在工作线程调用：拒绝远程盘、设备路径、重解析点和扩展名不匹配的文件。
    // 成功返回 C:/... 形式的绝对路径，失败返回空字符串。
    static QString localFile(const QString& path, bool subtitle = false);
    // 将验证后的路径转换为支持长路径的原生 Windows 文件名。
    static QString nativePath(const QString& path);
    // 工作线程使用。输入为 localFile 验证过的路径。身份只在内存中保留。
    static QByteArray localIdentity(const QString& cleanAbsolutePath);
    static QString renameLocal(const QString& oldPath, const QString& base, QString& newPath,
                               bool& sharing, const QByteArray& expectedIdentity = {});
    // 仅在磁盘改名成功后，从模型线程同步浏览器与队列。
    void renamed(const QString& oldPath, const QString& newPath);

    QAbstractItemModel* files() const;
    QAbstractItemModel* queue() const;
    QString folder() const;
    QString query() const;
    bool recursive() const;
    bool scanning() const;
    bool canBack() const;
    bool canPrevious() const { return hasStep(-1); }
    bool canNext() const { return hasStep(1); }
    int count() const;
    int queueCount() const;
    int current() const;
    QString currentPath() const;
    int loop() const;

    void setQuery(const QString& text);
    void setRecursive(bool enabled);
    void setLoop(int mode);

    Q_INVOKABLE void browse(const QString& path);
    Q_INVOKABLE void back();
    Q_INVOKABLE void up();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void subtitleMode(bool enabled);
    void stopSelection();
    Q_INVOKABLE void activate(int row);
    Q_INVOKABLE void enqueue(int row);
    Q_INVOKABLE void playAll();
    Q_INVOKABLE void playRow(int row);
    Q_INVOKABLE void step(int delta);
    Q_INVOKABLE bool hasStep(int delta) const;
    Q_INVOKABLE void move(int from, int to);
    Q_INVOKABLE void playNext(int row);
    Q_INVOKABLE void remove(int row);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void shuffle();
    Q_INVOKABLE void sortFiles(int key, bool desc);
    Q_INVOKABLE void sortQueue(int key, bool desc);
    Q_INVOKABLE void request(int row, bool inQueue = false);
    Q_INVOKABLE void moving(bool fast);

signals:
    void changed();
    void play(QString path);
    void subtitle(QString path);
    void notice(QString text);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
