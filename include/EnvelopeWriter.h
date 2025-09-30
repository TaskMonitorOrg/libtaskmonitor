/*-
 * SPDX-License-Identifier: MIT
 *-
 * @date      2021-2022
 * @author    Alin Popa <alin.popa@fxdata.ro>
 * @copyright MIT
 * @brief     EnvelopeWriter Class
 * @details   IPC Envelope writer helper class
 *-
 */

#pragma once

#include <string>

#include "Envelope.pb.h"
#include "IAsyncEnvelope.h"

namespace tkm
{

class EnvelopeWriter : public IAsyncEnvelope, public std::enable_shared_from_this<EnvelopeWriter>
{
public:
  explicit EnvelopeWriter(int fd);
  EnvelopeWriter(EnvelopeWriter const &) = delete;
  auto operator=(EnvelopeWriter const &) -> EnvelopeWriter & = delete;
  EnvelopeWriter(EnvelopeWriter &&) = delete;
  auto operator=(EnvelopeWriter &&) -> EnvelopeWriter & = delete;
  ~EnvelopeWriter() = default;

  auto send(const tkm::msg::Envelope &envelope, const struct sockaddr *destAddr, socklen_t addrLen) -> IAsyncEnvelope::Status;
  auto send(const tkm::msg::Envelope &envelope) -> IAsyncEnvelope::Status;

  auto flush(const struct sockaddr *destAddr, socklen_t addrLen) -> bool;
  auto flush() -> bool;

private:
  auto flushInternal(const struct sockaddr *destAddr, socklen_t addrLen) -> bool;
};

} // namespace tkm
