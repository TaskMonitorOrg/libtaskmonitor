/*-
 * SPDX-License-Identifier: MIT
 *-
 * @date      2021-2022
 * @author    Alin Popa <alin.popa@triboo-tech.ro>
 * @copyright MIT
 * @brief     EnvelopeReader Class
 * @details   IPC Envelope reader helper class
 *-
 */

#include <cerrno>
#include <cstring>
#include <unistd.h>

#include "EnvelopeReader.h"
#include <google/protobuf/io/coded_stream.h>

namespace pbio = google::protobuf::io;

namespace tkm
{

EnvelopeReader::EnvelopeReader(int fd)
: IAsyncEnvelope("EnvelopeReader", fd)
{
}

auto EnvelopeReader::next(tkm::msg::Envelope &envelope,
                          struct sockaddr *destAddr,
                          socklen_t addrLen) -> IAsyncEnvelope::Status
{
  std::scoped_lock lk(m_mutex);

  while (true) {
    const auto status = parseBuffer(envelope);
    if (status != Status::Again) {
      return status;
    }

    // Only a partial message can be left in the buffer. Move it to the front, so we always have
    // space for the rest of it.
    if (m_bufferBegin > 0) {
      m_bufferOffset -= m_bufferBegin;
      memmove(m_buffer, m_buffer + m_bufferBegin, m_bufferOffset);
      m_bufferBegin = 0;
    }

    const auto retVal = ::recvfrom(m_fd,
                                   m_buffer + m_bufferOffset,
                                   sizeof(m_buffer) - m_bufferOffset,
                                   MSG_DONTWAIT,
                                   destAddr,
                                   &addrLen);
    if (retVal < 0) {
      if (errno == EINTR) {
        continue;
      }
      return (errno == EAGAIN) ? Status::Again : Status::Error;
    }
    if (retVal == 0) {
      return Status::EndOfFile; // A partial message in buffer cannot be completed anymore
    }
    m_bufferOffset += static_cast<size_t>(retVal);
  }
}

auto EnvelopeReader::parseBuffer(tkm::msg::Envelope &envelope) -> IAsyncEnvelope::Status
{
  const auto *data = m_buffer + m_bufferBegin;
  const auto available = m_bufferOffset - m_bufferBegin;

  // The smallest frame has the header size, so the varint is complete after this check
  if (available < GAsyncHeaderSize) {
    return Status::Again;
  }

  pbio::CodedInputStream header(data, static_cast<int>(GAsyncHeaderSize));
  uint32_t messageSize = 0;
  if (!header.ReadVarint32(&messageSize) || messageSize > GAsyncMaxEnvelopeSize) {
    bufferReset();
    return Status::Error; // Invalid header or a message which never fits in our buffer
  }

  const auto frameSize = messageSize + GAsyncHeaderSize;
  if (available < frameSize) {
    return Status::Again; // We don't have the complete message
  }

  if (!envelope.ParseFromArray(data + header.CurrentPosition(), static_cast<int>(messageSize))) {
    bufferReset();
    return Status::Error;
  }

  if (available == frameSize) {
    bufferReset();
  } else {
    m_bufferBegin += static_cast<uint32_t>(frameSize);
  }

  return Status::Ok;
}

auto EnvelopeReader::next(tkm::msg::Envelope &envelope) -> IAsyncEnvelope::Status
{
  return next(envelope, nullptr, 0);
}

} // namespace tkm
