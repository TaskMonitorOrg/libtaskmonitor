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

#include <sstream>
#include <string>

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

  static auto verbose() -> Message { return Message{Message::Type::Verbose}; }
  static auto debug() -> Message { return Message{Message::Type::Debug}; }
  static auto info() -> Message { return Message{Message::Type::Info}; }
  static auto notice() -> Message { return Message{Message::Type::Notice}; }
  static auto warn() -> Message { return Message{Message::Type::Warn}; }
  static auto error() -> Message { return Message{Message::Type::Error}; }
  static auto fatal() -> Message { return Message{Message::Type::Fatal}; }

  static void connectLogger(const std::string &appId, const std::string &sockPath = "/run/taskmonitor/logger.sock");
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

#define logVerbose() ::tkm::Logger::verbose()
#define logDebug() ::tkm::Logger::debug()
#define logInfo() ::tkm::Logger::info()
#define logNotice() ::tkm::Logger::notice()
#define logWarn() ::tkm::Logger::warn()
#define logError() ::tkm::Logger::error()
#define logFatal() ::tkm::Logger::fatal()

} // namespace tkm
