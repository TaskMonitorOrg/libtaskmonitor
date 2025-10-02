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

#include <fcntl.h>
#include <mutex>
#include <string>
#include <unistd.h>

#include <sys/socket.h>

namespace tkm
{

constexpr size_t GAsyncBufferSize = 524288;

class IAsyncEnvelope
{
public:
  enum class Status { Ok, Error, Again, EndOfFile };

public:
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
  }

protected:
  std::string m_name{};
  int m_fd = -1;
  std::mutex m_mutex;
  size_t m_bufferOffset = 0;
  bool m_closeFdOnDelete = false;
  unsigned char m_buffer[GAsyncBufferSize]{};
};

} // namespace tkm
