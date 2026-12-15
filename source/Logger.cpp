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

#include <fcntl.h>
#include <poll.h>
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

enum class SendStatus { Sent, QueueFull, Failed };

auto sendDatagram(const string &data) -> SendStatus
{
  // If the server was restarted the first send fails, so reconnect and retry once
  for (int attempt = 0; attempt < 2; attempt++) {
    if (!ensureConnected()) {
      return SendStatus::Failed;
    }

    ssize_t ret = -1;
    do {
      ret = ::send(connFd, data.data(), data.size(), MSG_NOSIGNAL);
    } while (ret < 0 && errno == EINTR);

    if (ret >= 0) {
      return SendStatus::Sent;
    }
    // The connection is still valid if the server queue is full or if the entry is too large for a
    // datagram
    if (errno == EAGAIN) {
      return SendStatus::QueueFull;
    }
    if (errno == ENOBUFS || errno == EMSGSIZE) {
      return SendStatus::Failed;
    }
    closeConnection();
  }
  return SendStatus::Failed;
}

auto waitWritable(int fd, std::chrono::steady_clock::time_point deadline) -> bool
{
  using std::chrono::milliseconds;

  while (true) {
    const auto timeLeft =
        std::chrono::ceil<milliseconds>(deadline - std::chrono::steady_clock::now()).count();
    if (timeLeft <= 0) {
      return false;
    }

    pollfd pfd{};
    pfd.fd = fd;
    pfd.events = POLLOUT;
    const auto count = ::poll(&pfd, 1, static_cast<int>(timeLeft));
    if (count > 0) {
      return true; // a connection error is reported by the next send
    }
    if (count < 0 && errno != EINTR) {
      return false;
    }
  }
}

// Read the clock once and split the time into seconds and the microseconds component
template <class Clock>
void getTime(uint64_t &sec, uint32_t &usec)
{
  using std::chrono::duration_cast;
  using std::chrono::microseconds;
  constexpr uint64_t usecPerSec = 1000000;

  const auto total = static_cast<uint64_t>(
      duration_cast<microseconds>(Clock::now().time_since_epoch()).count());
  sec = total / usecPerSec;
  usec = static_cast<uint32_t>(total % usecPerSec);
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
  Entry entry;
  entry.type = m_type;
  entry.message = m_stream.str();
  // The application must not block on logging, the entry is dropped if it cannot be sent now
  Logger::sendEntry(entry);
  errno = savedErrno;
}

Logger::Entry::Entry()
: cpid(::getpid())
{
  getTime<std::chrono::system_clock>(systemTimeSec, systemTimeUsec);
  getTime<std::chrono::steady_clock>(monotonicTimeSec, monotonicTimeUsec);
}

auto Logger::sendEntry(const Entry &entry, std::chrono::milliseconds timeout) -> bool
{
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  string data;

  {
    std::lock_guard<std::mutex> lock(connMutex);

    if (!ensureConnected()) {
      return false;
    }

    msg::logger::LogEntry logEntry;
    logEntry.set_app_name(entry.appName.empty() ? m_appId : entry.appName);
    logEntry.set_cpid(static_cast<uint32_t>(entry.cpid));
    logEntry.set_pid(0); // updated by taskmonitor with root context PID before forwarding to collector
    logEntry.set_cid(0); // updated by taskmonitor before forwarding to collector
    logEntry.set_prio(toPriority(entry.type));
    logEntry.set_message(entry.message);
    logEntry.set_system_time_sec(entry.systemTimeSec);
    logEntry.set_system_time_usec(entry.systemTimeUsec);
    logEntry.set_monotonic_time_sec(entry.monotonicTimeSec);
    logEntry.set_monotonic_time_usec(entry.monotonicTimeUsec);
    if (!logEntry.SerializeToString(&data)) {
      return false;
    }
  }

  while (true) {
    int waitFd = -1;
    {
      std::lock_guard<std::mutex> lock(connMutex);
      const auto status = sendDatagram(data);
      if (status != SendStatus::QueueFull || timeout.count() <= 0) {
        return status == SendStatus::Sent;
      }
      // Wait without the lock to not block other threads. They can close the connection.
      waitFd = ::fcntl(connFd, F_DUPFD_CLOEXEC, 0);
    }
    if (waitFd < 0) {
      return false;
    }
    const bool writable = waitWritable(waitFd, deadline);
    ::close(waitFd);
    if (!writable) {
      return false;
    }
  }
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
