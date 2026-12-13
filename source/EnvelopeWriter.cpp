/*-
 * SPDX-License-Identifier: MIT
 *-
 * @date      2021-2022
 * @author    Alin Popa <alin.popa@triboo-tech.ro>
 * @copyright MIT
 * @brief     EnvelopeWriter Class
 * @details   IPC Envelope writer helper class
 *-
 */

#include <cerrno>
#include <chrono>
#include <cstring>
#include <poll.h>
#include <sys/types.h>
#include <unistd.h>

#include "EnvelopeWriter.h"
#include <google/protobuf/io/coded_stream.h>

namespace pbio = google::protobuf::io;

namespace tkm
{

// Total time a flush can wait for the peer to read data
constexpr auto GFlushTimeout = std::chrono::milliseconds(1000);

static auto waitWritable(int fd, std::chrono::steady_clock::time_point deadline) -> bool
{
  const auto timeLeft =
      std::chrono::ceil<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
  if (timeLeft.count() <= 0) {
    return false;
  }

  // Socket errors are reported by the next send call
  struct pollfd pfd = {};
  pfd.fd = fd;
  pfd.events = POLLOUT;
  const auto retVal = ::poll(&pfd, 1, static_cast<int>(timeLeft.count()));
  return (retVal > 0) || (retVal < 0 && errno == EINTR);
}

EnvelopeWriter::EnvelopeWriter(int fd)
: IAsyncEnvelope("EnvelopeWriter", fd)
{
}

auto EnvelopeWriter::send(const tkm::msg::Envelope &envelope,
                          const struct sockaddr *destAddr,
                          socklen_t addrLen) -> IAsyncEnvelope::Status
{
  const auto envelopeSize = envelope.ByteSizeLong();
  if (envelopeSize > GAsyncMaxEnvelopeSize) {
    return Status::Error;
  }

  const auto frameSize = envelopeSize + GAsyncHeaderSize;
  std::scoped_lock lk(m_mutex);

  if (frameSize > (sizeof(m_buffer) - m_bufferOffset)) {
    if (!flushInternal(destAddr, addrLen)) {
      return Status::Error;
    }
  }

  // The complete frame fits in buffer. Use the sizes cached by ByteSizeLong to serialize directly.
  auto *frameBegin = m_buffer + m_bufferOffset;
  auto *frameEnd = frameBegin + frameSize;
  auto *pos = pbio::CodedOutputStream::WriteVarint32ToArray(static_cast<uint32_t>(envelopeSize),
                                                            frameBegin);
  pos = envelope.SerializeWithCachedSizesToArray(pos);
  memset(pos, 0, static_cast<size_t>(frameEnd - pos)); // Don't send old buffer content as padding
  m_bufferOffset += frameSize;

  return Status::Ok;
}

auto EnvelopeWriter::send(const tkm::msg::Envelope &envelope) -> IAsyncEnvelope::Status
{
  return send(envelope, nullptr, 0);
}

auto EnvelopeWriter::flush(const struct sockaddr *destAddr, socklen_t addrLen) -> bool
{
  std::scoped_lock lk(m_mutex);
  return flushInternal(destAddr, addrLen);
}

auto EnvelopeWriter::flush() -> bool
{
  return flush(nullptr, 0);
}

auto EnvelopeWriter::flushInternal(const struct sockaddr *destAddr, socklen_t addrLen) -> bool
{
  std::chrono::steady_clock::time_point deadline{};
  size_t sentSize = 0;
  auto retryWait = false;
  auto status = true;

  while ((sentSize < m_bufferOffset) && status) {
    const auto retVal = ::sendto(m_fd,
                                 m_buffer + sentSize,
                                 m_bufferOffset - sentSize,
                                 MSG_DONTWAIT | MSG_NOSIGNAL,
                                 destAddr,
                                 addrLen);
    if (retVal > 0) {
      sentSize += static_cast<size_t>(retVal);
      retryWait = false;
    } else if (retVal == 0) {
      status = false; // File descriptor closed
    } else if (errno == EAGAIN) {
      if (deadline == std::chrono::steady_clock::time_point{}) {
        deadline = std::chrono::steady_clock::now() + GFlushTimeout;
      }
      if (retryWait) {
        // For unconnected datagram sockets poll cannot see that the peer queue is full and returns
        // immediately. Don't use the CPU while we wait.
        usleep(1000);
      }
      status = waitWritable(m_fd, deadline);
      retryWait = true;
    } else if (errno != EINTR) {
      status = false;
    }
  }

  // Time to reset the buffer
  bufferReset();

  return status;
}

} // namespace tkm
