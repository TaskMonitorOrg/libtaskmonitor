/*-
 * SPDX-License-Identifier: MIT
 *-
 * @date      2021-2022
 * @author    Alin Popa <alin.popa@triboo-tech.ro>
 * @copyright MIT
 * @brief     IAsyncEnvelope Class
 * @details   AsyncEnvelope interface
 *-
 */

#pragma once

#include <cstdint>
#include <fcntl.h>
#include <mutex>
#include <string>
#include <unistd.h>

#include <sys/socket.h>

namespace tkm
{

constexpr size_t GAsyncBufferSize = 524288;

// Wire format: varint32(N) | N bytes of envelope | padding. The frame size is always N + 8, the
// envelope follows the varint directly and the unused header bytes are left at the end as padding.
constexpr size_t GAsyncHeaderSize = sizeof(uint64_t);
constexpr size_t GAsyncMaxEnvelopeSize = GAsyncBufferSize - GAsyncHeaderSize;

class IAsyncEnvelope
{
public:
  enum class Status { Ok, Error, Again, EndOfFile };

public:
  // The buffer is intentionally not initialized, so its memory is committed only when used
  // NOLINTNEXTLINE(hicpp-member-init)
  explicit IAsyncEnvelope(std::string name, int fd)
  : m_name(std::move(name))
  , m_fd(fd)
  {
    if (fd > 0) {
      fcntl(fd, F_SETFL, O_NONBLOCK);
    }
  }
  IAsyncEnvelope(IAsyncEnvelope const &) = delete;
  auto operator=(IAsyncEnvelope const &) -> IAsyncEnvelope & = delete;
  IAsyncEnvelope(IAsyncEnvelope &&) = delete;
  auto operator=(IAsyncEnvelope &&) -> IAsyncEnvelope & = delete;

  ~IAsyncEnvelope()
  {
    if (m_closeFdOnDelete) {
      if (m_fd > 0) {
        ::close(m_fd);
      }
    }
  }

public:
  [[nodiscard]] auto getFD() const { return m_fd; }
  void resetFileDescriptor(int fd) { m_fd = fd; }
  void setCloseOnDelete(bool state) { m_closeFdOnDelete = state; }

protected:
  void bufferReset()
  {
    m_bufferOffset = 0;
    m_bufferBegin = 0;
  }

protected:
  std::string m_name{};
  int m_fd = -1;
  std::mutex m_mutex;
  size_t m_bufferOffset = 0; // End of valid data in buffer
  bool m_closeFdOnDelete = false;
  unsigned char m_buffer[GAsyncBufferSize];
  // Start of unread data in buffer. Uses the padding after m_buffer, so on 64 bit targets the size
  // and the layout of the class are the same as before this member was added.
  uint32_t m_bufferBegin = 0;
};

} // namespace tkm
