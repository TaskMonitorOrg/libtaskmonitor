/*-
 * SPDX-License-Identifier: MIT
 *-
 * @date      2026
 * @author    Alin Popa <alin.popa@triboo-tech.ro>
 * @copyright MIT
 * @brief     EnvelopeWriter Class Unit Tests
 * @details   GTests for EnvelopeWriter class
 *-
 */

#include <cstdio>
#include <ctime>
#include <sys/un.h>
#include <thread>

#include "EnvelopeTest.h"

using namespace tkm;

class GTestEnvelopeWriter : public EnvelopeTest
{
protected:
  auto receiveRaw(size_t size) const -> std::string
  {
    std::string data(size, '\x01');
    size_t received = 0;
    while (received < size && waitFor(m_readFd, POLLIN)) {
      const auto count = ::recv(m_readFd, &data[received], size - received, MSG_DONTWAIT);
      if (count <= 0) {
        break;
      }
      received += static_cast<size_t>(count);
    }
    data.resize(received);
    return data;
  }
};

// The bytes on the wire cannot be changed without breaking the other projects. The messages with
// decreasing size also check that the padding doesn't contain data from the previous messages.
TEST_F(GTestEnvelopeWriter, WireFormat)
{
  for (const size_t size : {100000U, 16384U, 16383U, 300U, 128U, 127U, 50U, 1U, 0U}) {
    const auto envelope = createEnvelope(size);
    const auto frame = createFrame(envelope);

    ASSERT_EQ(m_writer->send(envelope), Status::Ok);
    ASSERT_TRUE(m_writer->flush());
    ASSERT_TRUE(receiveRaw(frame.size()) == frame) << "size=" << size;
  }
}

TEST_F(GTestEnvelopeWriter, SendIsBuffered)
{
  msg::Envelope envelope;
  ASSERT_EQ(m_writer->send(createEnvelope(10)), Status::Ok);
  EXPECT_EQ(m_reader->next(envelope), Status::Again);
  ASSERT_TRUE(m_writer->flush());
  EXPECT_EQ(m_reader->next(envelope), Status::Ok);
}

TEST_F(GTestEnvelopeWriter, FlushEmpty)
{
  EXPECT_TRUE(m_writer->flush());
}

TEST_F(GTestEnvelopeWriter, PeerClosed)
{
  ::shutdown(m_readFd, SHUT_RDWR);
  ASSERT_EQ(m_writer->send(createEnvelope(10)), Status::Ok);
  EXPECT_FALSE(m_writer->flush());
}

TEST_F(GTestEnvelopeWriter, MaxEnvelopeSize)
{
  const auto accepted = createEnvelopeWithSize(GAsyncMaxEnvelopeSize);
  const auto refused = createEnvelopeWithSize(GAsyncMaxEnvelopeSize + 1);
  ASSERT_EQ(accepted.ByteSizeLong(), GAsyncMaxEnvelopeSize);
  ASSERT_EQ(refused.ByteSizeLong(), GAsyncMaxEnvelopeSize + 1);

  // A refused message must not change the messages already in buffer
  ASSERT_EQ(m_writer->send(createEnvelope(5)), Status::Ok);
  ASSERT_EQ(m_writer->send(refused), Status::Error);

  auto sendStatus = Status::Error;
  auto flushStatus = false;
  std::thread sender([&]() {
    sendStatus = m_writer->send(accepted);
    flushStatus = m_writer->flush();
  });

  msg::Envelope first;
  msg::Envelope second;
  EXPECT_EQ(readNext(first), Status::Ok);
  EXPECT_EQ(readNext(second), Status::Ok);
  sender.join();

  EXPECT_EQ(sendStatus, Status::Ok);
  EXPECT_TRUE(flushStatus);
  EXPECT_TRUE(first.SerializeAsString() == createEnvelope(5).SerializeAsString());
  EXPECT_TRUE(second.SerializeAsString() == accepted.SerializeAsString());
}

// More data than the buffer size, so send has to flush while the peer is reading
TEST_F(GTestEnvelopeWriter, AutoFlush)
{
  constexpr size_t messageCount = 5000;
  auto sendStatus = true;

  std::thread sender([&]() {
    for (size_t i = 0; i < messageCount && sendStatus; i++) {
      sendStatus = (m_writer->send(createEnvelope(i % 3000)) == Status::Ok);
    }
    sendStatus = sendStatus && m_writer->flush();
  });

  size_t count = 0;
  for (; count < messageCount; count++) {
    msg::Envelope envelope;
    if (readNext(envelope) != Status::Ok ||
        envelope.SerializeAsString() != createEnvelope(count % 3000).SerializeAsString()) {
      break;
    }
  }
  sender.join();

  EXPECT_TRUE(sendStatus);
  EXPECT_EQ(count, messageCount);
}

// The flush has to continue when the peer reads the data, not after a fixed sleep time
TEST_F(GTestEnvelopeWriter, FlushResumesWhenPeerReads)
{
  auto readStatus = Status::Error;
  ASSERT_EQ(m_writer->send(createEnvelope(500000)), Status::Ok);

  const auto start = std::chrono::steady_clock::now();
  std::thread receiver([&]() {
    msg::Envelope envelope;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    readStatus = readNext(envelope);
  });
  const auto flushStatus = m_writer->flush();
  const auto elapsed = elapsedMs(start);
  receiver.join();

  EXPECT_TRUE(flushStatus);
  EXPECT_EQ(readStatus, Status::Ok);
  EXPECT_LT(elapsed, 200);
}

TEST_F(GTestEnvelopeWriter, FlushTimeout)
{
  ASSERT_EQ(m_writer->send(createEnvelope(500000)), Status::Ok);
  const auto start = std::chrono::steady_clock::now();
  EXPECT_FALSE(m_writer->flush());
  const auto elapsed = elapsedMs(start);
  EXPECT_GE(elapsed, 900);
  EXPECT_LT(elapsed, 3000);
}

// Connection less communication
class GTestEnvelopeDatagram : public EnvelopeTest
{
protected:
  void SetUp() override
  {
    m_writeFd = createSocket("writer", m_writerAddr);
    m_readFd = createSocket("reader", m_readerAddr);
    ASSERT_GE(m_writeFd, 0);
    ASSERT_GE(m_readFd, 0);
    m_writer = std::make_unique<EnvelopeWriter>(m_writeFd);
    m_reader = std::make_unique<EnvelopeReader>(m_readFd);
  }

  auto flushToReader() -> bool
  {
    return m_writer->flush(reinterpret_cast<const struct sockaddr *>(&m_readerAddr),
                           sizeof(m_readerAddr));
  }

  // Bind to an abstract address, so no file is created
  static auto createSocket(const char *name, struct sockaddr_un &addr) -> int
  {
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path + 1, sizeof(addr.sun_path) - 1, "tkm-gtest-%d-%s", getpid(), name);

    const int fd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
    if (fd >= 0 && ::bind(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0) {
      ::close(fd);
      return -1;
    }
    return fd;
  }

protected:
  struct sockaddr_un m_writerAddr = {};
  struct sockaddr_un m_readerAddr = {};
};

TEST_F(GTestEnvelopeDatagram, SenderAddress)
{
  struct sockaddr_un from = {};
  auto *fromAddr = reinterpret_cast<struct sockaddr *>(&from);
  msg::Envelope envelope;

  // Two messages in the same datagram
  ASSERT_EQ(m_writer->send(createEnvelope(5)), Status::Ok);
  ASSERT_EQ(m_writer->send(createEnvelope(6)), Status::Ok);
  ASSERT_TRUE(flushToReader());

  for (const size_t size : {5U, 6U}) {
    ASSERT_EQ(m_reader->next(envelope, fromAddr, sizeof(from)), Status::Ok);
    EXPECT_EQ(envelope.mesg().value().size(), size);
    EXPECT_STREQ(from.sun_path + 1, m_writerAddr.sun_path + 1);
  }
  EXPECT_EQ(m_reader->next(envelope, fromAddr, sizeof(from)), Status::Again);
}

// When the peer queue is full poll reports the socket as writable. We have to timeout without
// using the CPU.
TEST_F(GTestEnvelopeDatagram, FullQueueTimeout)
{
  auto status = true;
  long elapsed = 0;
  clock_t cpuTime = 0;

  for (int i = 0; i < 100000 && status; i++) {
    const auto start = std::chrono::steady_clock::now();
    const auto cpuStart = clock();
    ASSERT_EQ(m_writer->send(createEnvelope(5)), Status::Ok);
    status = flushToReader();
    cpuTime = clock() - cpuStart;
    elapsed = elapsedMs(start);
  }

  EXPECT_FALSE(status);
  EXPECT_GE(elapsed, 900);
  EXPECT_LT(elapsed, 3000);
  EXPECT_LT(cpuTime, CLOCKS_PER_SEC / 2);
}

int main(int argc, char **argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
