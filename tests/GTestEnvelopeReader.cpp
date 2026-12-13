/*-
 * SPDX-License-Identifier: MIT
 *-
 * @date      2026
 * @author    Alin Popa <alin.popa@triboo-tech.ro>
 * @copyright MIT
 * @brief     EnvelopeReader Class Unit Tests
 * @details   GTests for EnvelopeReader class
 *-
 */

#include <algorithm>
#include <random>
#include <thread>
#include <vector>

#include "EnvelopeTest.h"

using namespace tkm;

class GTestEnvelopeReader : public EnvelopeTest
{
};

TEST_F(GTestEnvelopeReader, NoData)
{
  msg::Envelope envelope;
  EXPECT_EQ(m_reader->next(envelope), Status::Again);
}

TEST_F(GTestEnvelopeReader, EndOfFile)
{
  msg::Envelope envelope;
  closeWriteEnd();
  EXPECT_EQ(m_reader->next(envelope), Status::EndOfFile);
}

TEST_F(GTestEnvelopeReader, InvalidDescriptor)
{
  msg::Envelope envelope;
  EnvelopeReader reader(-1);
  EXPECT_EQ(reader.next(envelope), Status::Error);
}

TEST_F(GTestEnvelopeReader, EmptyEnvelope)
{
  msg::Envelope envelope = createEnvelope(10);
  ASSERT_TRUE(sendRaw(createFrame(msg::Envelope())));
  ASSERT_EQ(m_reader->next(envelope), Status::Ok);
  EXPECT_EQ(envelope.ByteSizeLong(), 0U);
}

// All messages received with one read are available, even if the peer closed the connection
TEST_F(GTestEnvelopeReader, BatchThenEndOfFile)
{
  std::string data;
  for (size_t i = 0; i < 100; i++) {
    data += createFrame(createEnvelope(i));
  }
  ASSERT_TRUE(sendRaw(data));
  closeWriteEnd();

  msg::Envelope envelope;
  for (size_t i = 0; i < 100; i++) {
    ASSERT_EQ(m_reader->next(envelope), Status::Ok) << i;
    ASSERT_EQ(envelope.SerializeAsString(), createEnvelope(i).SerializeAsString()) << i;
  }
  EXPECT_EQ(m_reader->next(envelope), Status::EndOfFile);
}

// The message must not be available before the last byte is received, padding included
TEST_F(GTestEnvelopeReader, ByteByByte)
{
  const auto expected = createEnvelope(300);
  const auto frame = createFrame(expected);
  msg::Envelope envelope;

  for (size_t i = 0; i < frame.size() - 1; i++) {
    ASSERT_TRUE(sendRaw(frame.substr(i, 1)));
    ASSERT_EQ(m_reader->next(envelope), Status::Again) << i;
  }
  ASSERT_TRUE(sendRaw(frame.substr(frame.size() - 1)));
  ASSERT_EQ(m_reader->next(envelope), Status::Ok);
  EXPECT_EQ(envelope.SerializeAsString(), expected.SerializeAsString());
}

TEST_F(GTestEnvelopeReader, RandomFragments)
{
  std::mt19937 random(1); // Fixed seed to have the same data on every run
  std::vector<msg::Envelope> expected;
  std::string data;

  for (size_t i = 0; i < 2000; i++) {
    expected.push_back(createEnvelope(i % 200 == 0 ? random() % 500000 : random() % 400));
    data += createFrame(expected.back());
  }

  std::thread sender([&]() {
    size_t offset = 0;
    while (offset < data.size()) {
      const size_t maxSize = (random() % 3 == 0) ? 30 : 9000;
      const auto size = std::min<size_t>(data.size() - offset, 1 + random() % maxSize);
      if (!sendRaw(data.substr(offset, size))) {
        break;
      }
      offset += size;
    }
    closeWriteEnd();
  });

  msg::Envelope envelope;
  auto status = Status::Ok;
  size_t count = 0;
  while ((status = readNext(envelope)) == Status::Ok) {
    if (count >= expected.size() ||
        envelope.SerializeAsString() != expected[count].SerializeAsString()) {
      ADD_FAILURE() << "Unexpected content for message " << count;
      break;
    }
    count++;
  }
  ::shutdown(m_readFd, SHUT_RDWR); // Unblock the sender if we stopped early
  sender.join();

  EXPECT_EQ(status, Status::EndOfFile);
  EXPECT_EQ(count, expected.size());
}

TEST_F(GTestEnvelopeReader, IncompleteMessageThenEndOfFile)
{
  msg::Envelope envelope;
  ASSERT_TRUE(sendRaw(createFrame(createEnvelope(500)).substr(0, 100)));
  EXPECT_EQ(m_reader->next(envelope), Status::Again);
  closeWriteEnd();
  EXPECT_EQ(m_reader->next(envelope), Status::EndOfFile);
}

TEST_F(GTestEnvelopeReader, InvalidHeader)
{
  msg::Envelope envelope;
  ASSERT_TRUE(sendRaw(std::string(16, '\xFF')));
  EXPECT_EQ(m_reader->next(envelope), Status::Error);
}

// A message which never fits in the buffer has to be refused
TEST_F(GTestEnvelopeReader, MessageTooLarge)
{
  msg::Envelope envelope;
  const auto tooLarge = createEnvelopeWithSize(GAsyncMaxEnvelopeSize + 1);
  ASSERT_EQ(tooLarge.ByteSizeLong(), GAsyncMaxEnvelopeSize + 1);
  ASSERT_TRUE(sendRaw(createFrame(tooLarge).substr(0, 100)));
  EXPECT_EQ(m_reader->next(envelope), Status::Error);
}

TEST_F(GTestEnvelopeReader, InvalidContent)
{
  msg::Envelope envelope;
  ASSERT_TRUE(sendRaw(std::string("\x04\xFF\xFF\xFF\xFF\0\0\0\0\0\0\0", 12)));
  EXPECT_EQ(m_reader->next(envelope), Status::Error);
}

int main(int argc, char **argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
