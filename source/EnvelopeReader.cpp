/*-
 * SPDX-License-Identifier: MIT
 *-
 * @date      2021-2022
 * @author    Alin Popa <alin.popa@fxdata.ro>
 * @copyright MIT
 * @brief     EnvelopeReader Class
 * @details   IPC Envelope reader helper class
 *-
 */

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>

#include "EnvelopeReader.h"
#include <google/protobuf/io/zero_copy_stream_impl.h>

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

  auto retVal = ::recvfrom(m_fd,
                           m_buffer + m_bufferOffset,
                           sizeof(m_buffer) - m_bufferOffset,
                           MSG_DONTWAIT,
                           destAddr,
                           &addrLen);
  if (retVal < 0) {
    if (errno == EWOULDBLOCK || (EWOULDBLOCK != EAGAIN && errno == EAGAIN)) {
      if (m_bufferOffset == 0) {
        return Status::Again;
      }
    } else {
      return Status::Error;
    }
  } else if (retVal == 0) {
    if (m_bufferOffset == 0) {
      return Status::EndOfFile;
    }
  } else {
    m_bufferOffset += static_cast<size_t>(retVal);
  }

  // Check if we have a complete envelope
  pbio::ArrayInputStream inputArray(m_buffer, static_cast<int>(m_bufferOffset));
  pbio::CodedInputStream codedInput(&inputArray);
  uint32_t messageSize;

  codedInput.ReadVarint32(&messageSize);
  if ((messageSize + sizeof(uint64_t)) > m_bufferOffset) {
    return Status::Again; // We don't have the complete message
  }

  codedInput.PushLimit(static_cast<int>(messageSize));
  if (!envelope.ParseFromCodedStream(&codedInput)) {
    bufferReset();
    return Status::Error;
  }

  if ((messageSize + sizeof(uint64_t)) < m_bufferOffset) {
    memmove(m_buffer,
            m_buffer + (sizeof(uint64_t) + messageSize),
            (m_bufferOffset - (sizeof(uint64_t) + messageSize)));
    m_bufferOffset -= messageSize + sizeof(uint64_t);
  } else {
    bufferReset();
  }

  return Status::Ok;
}

auto EnvelopeReader::next(tkm::msg::Envelope &envelope) -> IAsyncEnvelope::Status
{
  return next(envelope, nullptr, 0);
}

} // namespace tkm
