/*-
 * SPDX-License-Identifier: MIT
 *-
 * @date      2026
 * @author    Alin Popa <alin.popa@triboo-tech.ro>
 * @copyright MIT
 * @brief     EnvelopeTest Class
 * @details   Common fixture for envelope reader and writer tests
 *-
 */

#pragma once

#include <cerrno>
#include <chrono>
#include <gtest/gtest.h>
#include <memory>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

#include "EnvelopeReader.h"
#include "EnvelopeWriter.h"

namespace tkm
{

class EnvelopeTest : public ::testing::Test
{
protected:
  using Status = IAsyncEnvelope::Status;

  void SetUp() override
  {
    int fds[2] = {-1, -1};
    ASSERT_EQ(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);
    m_writeFd = fds[0];
    m_readFd = fds[1];
    m_writer = std::make_unique<EnvelopeWriter>(m_writeFd);
    m_reader = std::make_unique<EnvelopeReader>(m_readFd);
  }

  void TearDown() override
  {
    closeWriteEnd();
    ::close(m_readFd);
  }

  void closeWriteEnd()
  {
    if (m_writeFd >= 0) {
      ::close(m_writeFd);
      m_writeFd = -1;
    }
  }

  // Send bytes to the reader without using the EnvelopeWriter
  auto sendRaw(const std::string &data) const -> bool
  {
    size_t sent = 0;
    while (sent < data.size()) {
      const auto count =
          ::send(m_writeFd, data.data() + sent, data.size() - sent, MSG_DONTWAIT | MSG_NOSIGNAL);
      if (count > 0) {
        sent += static_cast<size_t>(count);
      } else if (errno != EAGAIN || !waitFor(m_writeFd, POLLOUT)) {
        return false;
      }
    }
    return true;
  }

  // Read the next message as an event loop does. Returns Again if nothing is received in time.
  auto readNext(msg::Envelope &envelope) -> Status
  {
    while (true) {
      const auto status = m_reader->next(envelope);
      if (status != Status::Again || !waitFor(m_readFd, POLLIN)) {
        return status;
      }
    }
  }

  static auto waitFor(int fd, short events) -> bool
  {
    struct pollfd pfd = {fd, events, 0};
    return ::poll(&pfd, 1, 5000) > 0;
  }

  static auto createEnvelope(size_t valueSize) -> msg::Envelope
  {
    msg::Envelope envelope;
    envelope.set_origin(msg::Envelope_Recipient_Monitor);
    envelope.set_target(msg::Envelope_Recipient_Collector);
    envelope.mutable_mesg()->set_value(
        std::string(valueSize, static_cast<char>('a' + (valueSize % 26))));
    return envelope;
  }

  // Create an envelope with the exact serialized size
  static auto createEnvelopeWithSize(size_t size) -> msg::Envelope
  {
    auto valueSize = size;
    auto envelope = createEnvelope(valueSize);
    while (envelope.ByteSizeLong() > size) {
      envelope = createEnvelope(--valueSize);
    }
    return envelope;
  }

  // Reference implementation for the wire format: varint32(N) | N bytes | padding up to N + 8.
  // Other projects depend on it, so don't replace this with code from the library.
  static auto createFrame(const msg::Envelope &envelope) -> std::string
  {
    const auto body = envelope.SerializeAsString();
    std::string frame;
    auto size = body.size();

    while (size > 0x7F) {
      frame += static_cast<char>((size & 0x7F) | 0x80);
      size >>= 7;
    }
    frame += static_cast<char>(size);
    frame += body;
    frame.resize(body.size() + 8, '\0');

    return frame;
  }

  static auto elapsedMs(std::chrono::steady_clock::time_point start) -> long
  {
    return static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - start)
                                 .count());
  }

protected:
  int m_writeFd = -1;
  int m_readFd = -1;
  std::unique_ptr<EnvelopeWriter> m_writer = nullptr;
  std::unique_ptr<EnvelopeReader> m_reader = nullptr;
};

} // namespace tkm
