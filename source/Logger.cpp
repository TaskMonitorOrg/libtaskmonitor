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

#include "Logger.h"

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <mutex>
#include <string>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "Logger.pb.h"

using std::string;

namespace tkm
{

namespace
{

using Priority = msg::logger::LogEntry::Priority;

// Connection state, protected by connMutex
std::mutex connMutex;
sockaddr_un connAddr{};
bool connConfigured = false;
int connFd = -1;

// The protocol priorities are ordered from fatal to verbose, opposite to Message::Type
auto toPriority(Logger::Message::Type type) -> Priority
{
  switch (type) {
  case Logger::Message::Type::Verbose:
    return msg::logger::LogEntry::verbose;
  case Logger::Message::Type::Debug:
    return msg::logger::LogEntry::debug;
  case Logger::Message::Type::Info:
    return msg::logger::LogEntry::info;
  case Logger::Message::Type::Notice:
    return msg::logger::LogEntry::notice;
  case Logger::Message::Type::Warn:
    return msg::logger::LogEntry::warn;
  case Logger::Message::Type::Error:
    return msg::logger::LogEntry::error;
  case Logger::Message::Type::Fatal:
    return msg::logger::LogEntry::fatal;
  }
  return msg::logger::LogEntry::info;
}

void closeConnection()
{
  if (connFd >= 0) {
    ::close(connFd);
    connFd = -1;
  }
}

// Returns true if already connected or if the connection was established
auto ensureConnected() -> bool
{
  if (connFd >= 0) {
    return true;
  }
  if (!connConfigured) {
    return false;
  }

  connFd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (connFd < 0) {
    return false;
  }
  if (::connect(connFd, reinterpret_cast<const sockaddr *>(&connAddr), sizeof(connAddr)) < 0) {
    closeConnection();
    return false;
  }
  return true;
}

void sendDatagram(const string &data)
{
  // If the server was restarted the first send fails, so reconnect and retry once
  for (int attempt = 0; attempt < 2; attempt++) {
    if (!ensureConnected()) {
      return;
    }

    ssize_t ret = -1;
    do {
      ret = ::send(connFd, data.data(), data.size(), MSG_NOSIGNAL);
    } while (ret < 0 && errno == EINTR);

    // Drop the entry if the server queue is full or the entry is too large for a datagram.
    // The connection is still valid and the application must not block on logging.
    if (ret >= 0 || errno == EAGAIN || errno == ENOBUFS || errno == EMSGSIZE) {
      return;
    }
    closeConnection();
  }
}

} // namespace

Logger *Logger::instance = nullptr;
string Logger::m_appId;
Logger::Message::Type Logger::m_level = Logger::Message::Type::Verbose;

void Logger::Message::print()
{
  if (m_type < Logger::getLogLevel()) {
    return;
  }

  const int savedErrno = errno; // logging should not alter the caller errno
  {
    std::lock_guard<std::mutex> lock(connMutex);

    if (ensureConnected()) {
      using std::chrono::duration_cast;
      using std::chrono::seconds;

      msg::logger::LogEntry entry;
      entry.set_app_name(m_appId);
      entry.set_pid(static_cast<uint32_t>(::getpid()));
      entry.set_cid(0); // updated by taskmonitor before forwarding to collector
      entry.set_prio(toPriority(m_type));
      entry.set_message(m_stream.str());
      entry.set_system_time_sec(static_cast<uint64_t>(
          duration_cast<seconds>(std::chrono::system_clock::now().time_since_epoch()).count()));
      entry.set_monotonic_time_sec(static_cast<uint64_t>(
          duration_cast<seconds>(std::chrono::steady_clock::now().time_since_epoch()).count()));

      string data;
      if (entry.SerializeToString(&data)) {
        sendDatagram(data);
      }
    }
  }
  errno = savedErrno;
}

void Logger::connectLogger(const string &appId, const string &sockPath)
{
  std::lock_guard<std::mutex> lock(connMutex);

  closeConnection();
  connConfigured = false;
  m_appId = appId;

  if (sockPath.empty() || sockPath.size() >= sizeof(connAddr.sun_path)) {
    std::cerr << "Invalid logger socket path: '" << sockPath << "'" << std::endl;
    return;
  }

  connAddr = {};
  connAddr.sun_family = AF_UNIX;
  std::memcpy(connAddr.sun_path, sockPath.c_str(), sockPath.size() + 1);
  connConfigured = true;

  // If the server is not available yet, the connection is retried on the next log message
  ensureConnected();
}

} // namespace tkm
