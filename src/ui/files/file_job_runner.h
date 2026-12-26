#pragma once

#include <QObject>
#include <QString>

#include <deque>
#include <functional>
#include <stop_token>

#include "core/background/work_queue.h"
#include "ui/files/file_operations.h"

namespace iv {

// Runs file jobs one at a time on the work queue, and tells how far the one running has got.
class FileJobRunner : public QObject {
    Q_OBJECT

public:
    using Work = std::function<FileJobResult(std::stop_token, const JobProgress&)>;
    using Finished = std::function<void(const FileJobResult&)>;

    explicit FileJobRunner(QObject* parent = nullptr);
    ~FileJobRunner() override;  // stops the job and waits for it

    bool busy() const { return m_busy || !m_waiting.empty(); }
    QString name() const { return m_name; }
    int done() const { return m_done; }
    int total() const { return m_total; }

    // Starts the work unless a job is running. finished runs on this object's thread when the
    // work ends, once busy is false again.
    void start(const QString& name, int total, Work work, Finished finished);
    // The same, but while jobs run or wait it waits for them rather than being dropped. Busy stays
    // true from one to the next.
    void startOrWait(const QString& name, int total, Work work, Finished finished);
    // Stops before the next file. Jobs waiting still run, but are told to stop from the start, so
    // that each says how it ended.
    void cancel();

signals:
    void changed();

private:
    struct Job {
        QString name;
        int total = 0;
        Work work;
        Finished finished;
        std::stop_source stop;
    };
    void run(Job job);

    WorkQueue& m_queue = WorkQueue::global();
    WorkQueue::GroupId m_group = m_queue.createGroup();
    bool m_busy = false;
    QString m_name;
    int m_done = 0;
    int m_total = 0;
    std::stop_source m_stop;
    std::deque<Job> m_waiting;
};

}  // namespace iv
