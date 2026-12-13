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

#pragma once

#include "Envelope.pb.h"
#include "IAsyncEnvelope.h"

namespace tkm
{

class EnvelopeReader : public IAsyncEnvelope, public std::enable_shared_from_this<EnvelopeReader>
{
public:
  explicit EnvelopeReader(int fd);
  EnvelopeReader(EnvelopeReader const &) = delete;
  auto operator=(EnvelopeReader const &) -> EnvelopeReader & = delete;
  EnvelopeReader(EnvelopeReader &&) = delete;
  auto operator=(EnvelopeReader &&) -> EnvelopeReader & = delete;
  ~EnvelopeReader() = default;

  // Buffered messages are returned first, without reading the socket. In this case destAddr is not
  // updated, so it keeps the address of the datagram which contained the message.
  auto next(tkm::msg::Envelope &envelope, struct sockaddr *destAddr, socklen_t addrLen) -> IAsyncEnvelope::Status;
  auto next(tkm::msg::Envelope &envelope) -> IAsyncEnvelope::Status;

private:
  auto parseBuffer(tkm::msg::Envelope &envelope) -> IAsyncEnvelope::Status;
};

} // namespace tkm
