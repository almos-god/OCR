#include "Logger.hpp"
#include <iomanip>
#include <iostream>

namespace CSFastNet {
namespace Utils {

Logger::Logger()
    : m_running(false), m_minLevel(LogLevel::Debug) {
}

Logger::~Logger() {
    Stop();
}

Logger& Logger::Instance() {
    static Logger instance;
    return instance;
}

void Logger::Initialize(const std::string& logFile, bool clearExisting) {
    if (m_running.load()) {
        return;
    }

    m_logFilePath = logFile;

    if (clearExisting) {
        m_logFile.open(logFile, std::ios::out | std::ios::trunc);
    } else {
        m_logFile.open(logFile, std::ios::out | std::ios::app);
    }

    if (!m_logFile.is_open()) {
        std::cerr << "[Logger] Failed to open log file: " << logFile << std::endl;
        return;
    }

    m_running = true;
    m_workerThread = std::thread(&Logger::WorkerThread, this);
}

void Logger::SetLogCallback(std::function<void(const std::string&)> callback) {
    std::lock_guard<std::mutex> lock(m_queueMutex);
    m_callback = callback;
}

void Logger::SetLogLevel(LogLevel level) {
    m_minLevel.store(level);
}

void Logger::Log(LogLevel level, const std::string& message) {
    if (level < m_minLevel.load()) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(m_queueMutex);
        m_logQueue.push({std::chrono::system_clock::now(), level, message});
    }
    m_cv.notify_one(); // 唤醒等待中的 Worker 线程
}

void Logger::Debug(const std::string& message) {
    Log(LogLevel::Debug, message);
}

void Logger::Info(const std::string& message) {
    Log(LogLevel::Info, message);
}

void Logger::Warning(const std::string& message) {
    Log(LogLevel::Warning, message);
}

void Logger::Error(const std::string& message) {
    Log(LogLevel::Error, message);
}

void Logger::Stop() {
    bool expected = true;
    if (!m_running.compare_exchange_strong(expected, false)) {
        return; // 已经停止，防止重复 Stop
    }

    m_cv.notify_all(); // 唤醒 Worker 线程使其准备退出

    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }

    if (m_logFile.is_open()) {
        m_logFile.flush();
        m_logFile.close();
    }
}

void Logger::WorkerThread() {
    while (true) {
        LogEntry entry;
        bool hasEntry = false;
        bool isQueueEmpty = false;

        {
            std::unique_lock<std::mutex> lock(m_queueMutex);

            // 队列为空且在运行状态时休眠，无需轮询
            m_cv.wait(lock, [this] {
                return !m_logQueue.empty() || !m_running.load();
            });

            // 如果通知退出且队列已清空，彻底结束循环
            if (!m_running.load() && m_logQueue.empty()) {
                break;
            }

            if (!m_logQueue.empty()) {
                entry = std::move(m_logQueue.front());
                m_logQueue.pop();
                hasEntry = true;
            }

            isQueueEmpty = m_logQueue.empty();
        }

        if (hasEntry) {
            auto time = std::chrono::system_clock::to_time_t(entry.timestamp);
            std::tm tm;
            localtime_r(&time, &tm);  // Linux 兼容

            const char* levelStr = "";
            switch (entry.level) {
                case LogLevel::Debug:   levelStr = "DEBUG"; break;
                case LogLevel::Info:    levelStr = "INFO"; break;
                case LogLevel::Warning: levelStr = "WARN"; break;
                case LogLevel::Error:   levelStr = "ERROR"; break;
            }

            std::stringstream ss;
            ss << "[" << std::put_time(&tm, "%Y-%m-%d %H:%M:%S") << "] ";
            ss << "[" << levelStr << "] ";
            ss << entry.message << "\n";

            std::string logStr = ss.str();

            if (m_logFile.is_open()) {
                m_logFile << logStr;

                // 仅当队列中攒下的日志全部处理完毕时才刷盘，平衡速度与可靠性
                if (isQueueEmpty) {
                    m_logFile.flush();
                }
            }

            if (m_callback) {
                try {
                    m_callback(logStr);
                } catch (...) {
                    // 防止回调抛出异常破坏日志线程
                }
            }
        }
    }
}

}
}