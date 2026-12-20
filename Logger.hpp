#pragma once

#include <string>
#include <cstdint>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <atomic>
#include <fstream>
#include <chrono>
#include <sstream>
#include <condition_variable>

namespace CSFastNet {
namespace Utils {

enum class LogLevel {
    Debug,
    Info,
    Warning,
    Error
};

class Logger {
public:
    static Logger& Instance();

    bool Initialize(const std::string& logFile = "debug.log",
                    bool clearExisting = false,
                    std::string *errorMessage = nullptr);

    void SetLogCallback(std::function<void(const std::string&)> callback);

    void SetLogLevel(LogLevel level);
    LogLevel GetLogLevel() const { return m_minLevel.load(); }

    void Log(LogLevel level, const std::string& message);

    void Debug(const std::string& message);
    void Info(const std::string& message);
    void Warning(const std::string& message);
    void Error(const std::string& message);

    void Stop();

    ~Logger();

private:
    Logger();

    void WorkerThread();
    void TrimLogFile();

    // 日志文件最大 1000 KB，超出后保留最新内容、覆盖最早的内容
    static constexpr std::uintmax_t MaxLogFileSize = 1000ULL * 1024ULL;
    // 超过上限后继续写入的缓冲量，攒够后再裁剪，避免每写一行都重写整个文件
    static constexpr std::uintmax_t TrimChunkSize = 64ULL * 1024ULL;

    struct LogEntry {
        std::chrono::system_clock::time_point timestamp;
        LogLevel level;
        std::string message;
    };

    std::mutex m_queueMutex;
    std::condition_variable m_cv;          // 条件变量：取代 sleep_for 轮询
    std::queue<LogEntry> m_logQueue;
    std::thread m_workerThread;
    std::atomic<bool> m_running;
    std::ofstream m_logFile;
    std::string m_logFilePath;
    std::function<void(const std::string&)> m_callback;
    std::atomic<LogLevel> m_minLevel;      // 改为 atomic，确保多线程读取无锁安全
};

// 优化后的宏：先判断日志级别，若低于设定级别则直接跳过字符串拼接与函数调用
#define LOG_DEBUG(msg) do { \
    if (CSFastNet::Utils::Logger::Instance().GetLogLevel() <= CSFastNet::Utils::LogLevel::Debug) \
        CSFastNet::Utils::Logger::Instance().Debug(msg); \
} while(0)

#define LOG_INFO(msg) do { \
    if (CSFastNet::Utils::Logger::Instance().GetLogLevel() <= CSFastNet::Utils::LogLevel::Info) \
        CSFastNet::Utils::Logger::Instance().Info(msg); \
} while(0)

#define LOG_WARN(msg) do { \
    if (CSFastNet::Utils::Logger::Instance().GetLogLevel() <= CSFastNet::Utils::LogLevel::Warning) \
        CSFastNet::Utils::Logger::Instance().Warning(msg); \
} while(0)

#define LOG_ERROR(msg) do { \
    if (CSFastNet::Utils::Logger::Instance().GetLogLevel() <= CSFastNet::Utils::LogLevel::Error) \
        CSFastNet::Utils::Logger::Instance().Error(msg); \
} while(0)

}
}