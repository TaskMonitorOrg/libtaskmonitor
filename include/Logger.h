/*-
 * SPDX-License-Identifier: MIT
 *-
 * @date      2026
 * @author    Alin Popa <alin.popa@triboo-tech.ro>
 * @copyright MIT
 * @brief     Logger Class
 * @details   Logger helper class
 *-
 */

#pragma once

#include <chrono>
#include <cstdint>
#include <sstream>
#include <string>
#include <sys/types.h>

namespace tkm
{

class Logger
{
public:
  static auto getInstance() noexcept -> Logger *
  {
    return (!instance) ? instance = new Logger : instance;
  }

  struct Message {
    enum class Type { Verbose, Debug, Info, Notice, Warn, Error, Fatal };

    explicit Message(Type type)
    : m_type(type) {};

    Message(Message const &) = delete;
    auto operator=(Message const &) -> Message & = delete;
    Message(Message &&) = delete;
    auto operator=(Message &&) -> Message & = delete;
    ~Message() { print(); }

    template <class T>
    auto operator<<(const T &val) -> Message &
    {
      m_stream << val;
      return *this;
    }

    auto operator<<(const char *val) -> Message &
    {
      m_stream << val;
      return *this;
    }

    auto operator<<(char *val) -> Message & { return operator<<(const_cast<const char *>(val)); }

    void print();

  private:
    const Type m_type{Type::Info};
    std::stringstream m_stream;
    friend class Logger;
  };

  // Log entry with all fields available, used to forward messages from other sources. 
  // The entry is created with the current process ID and the current time.
  struct Entry {
    Entry();

    std::string appName; // the application set with connectLogger is used if empty
    pid_t cpid;
    Message::Type type = Message::Type::Info;
    std::string message; // has to be valid UTF-8 text
    uint64_t systemTimeSec = 0;
    uint32_t systemTimeUsec = 0; // microseconds component [0, 999999]
    uint64_t monotonicTimeSec = 0;
    uint32_t monotonicTimeUsec = 0; // microseconds component [0, 999999]
  };

  static auto sendLogVerbose() -> Message { return Message{Message::Type::Verbose}; }
  static auto sendLogDebug() -> Message { return Message{Message::Type::Debug}; }
  static auto sendLogInfo() -> Message { return Message{Message::Type::Info}; }
  static auto sendLogNotice() -> Message { return Message{Message::Type::Notice}; }
  static auto sendLogWarn() -> Message { return Message{Message::Type::Warn}; }
  static auto sendLogError() -> Message { return Message{Message::Type::Error}; }
  static auto sendLogFatal() -> Message { return Message{Message::Type::Fatal}; }

  static void connectLogger(const std::string &appId, const std::string &sockPath = "/run/taskmonitor/logger.sock");
  // Send an entry without checking the log level. If the server queue is full wait at most the
  // timeout for the server to read from it. Returns false if the entry is lost.
  static auto sendEntry(const Entry &entry,
                        std::chrono::milliseconds timeout = std::chrono::milliseconds(0)) -> bool;
  static void setLogLevel(const Message::Type level) { m_level = level; };
  static inline auto getLogLevel() -> Message::Type { return m_level; };

public:
  Logger(Logger const &) = delete;
  auto operator=(Logger const &) -> Logger & = delete;
  Logger(Logger &&) = delete;
  auto operator=(Logger &&) -> Logger & = delete;

private:
  Logger() noexcept = default;
  ~Logger() = default;

private:
  static Logger *instance;
  static std::string m_appId;
  static Message::Type m_level;
};

} // namespace tkm
