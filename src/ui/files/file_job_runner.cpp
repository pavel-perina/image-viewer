#include "ui/files/file_job_runner.h"

#include <utility>

namespace iv {

namespace {

constexpr int kJobPriority = 100;

}  // namespace

FileJobRunner::FileJobRunner(QObject* parent) : QObject(parent) {}

FileJobRunner::~FileJobRunner() {
    // Running work posts its progress and result to this object, so it must finish first.
    m_stop.request_stop();
    m_queue.cancelGroup(m_group);
    m_queue.waitGroup(m_group);
}

void FileJobRunner::start(const QString& name, int total, Work work, Finished finished) {
    if (!busy()) {
        run({name, total, std::move(work), std::move(finished), {}});
    }
}

void FileJobRunner::startOrWait(const QString& name, int total, Work work, Finished finished) {
    Job job{name, total, std::move(work), std::move(finished), {}};
    if (busy()) {
        m_waiting.push_back(std::move(job));
    } else {
        run(std::move(job));
    }
}

void FileJobRunner::run(Job job) {
    m_busy = true;
    m_name = job.name;
    m_done = 0;
    m_total = job.total;
    m_stop = job.stop;
    emit changed();
    m_queue.submit(m_group, kJobPriority, [this, work = std::move(job.work), finished = std::move(job.finished), stop = m_stop.get_token()](std::stop_token) {
        const JobProgress progress = [this](int count) {
            QMetaObject::invokeMethod(this, [this, count] {
                m_done = count;
                emit changed();
            });
        };
        FileJobResult result = work(stop, progress);
        QMetaObject::invokeMethod(this, [this, finished, result = std::move(result)] {
            m_busy = false;
            emit changed();
            finished(result);
            if (!m_busy && !m_waiting.empty()) {
                Job next = std::move(m_waiting.front());
                m_waiting.pop_front();
                run(std::move(next));
            }
        });
    });
}

void FileJobRunner::cancel() {
    m_stop.request_stop();
    for (Job& job : m_waiting) {
        job.stop.request_stop();
    }
}

}  // namespace iv
