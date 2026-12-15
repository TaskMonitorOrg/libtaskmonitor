/*-
 * SPDX-License-Identifier: MIT
 *-
 * @date      2026
 * @author    Alin Popa <alin.popa@triboo-tech.ro>
 * @copyright MIT
 * @brief     GTestLogger Class
 * @details   GTest for Logger class
 *-
 */

#include <array>
#include <chrono>
#include <cstring>
#include <gtest/gtest.h>
#include <string>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

#include "Logger.h"
#include "Logger.pb.h"

using std::chrono::milliseconds;
using std::chrono::steady_clock;
using tkm::Logger;
using tkm::msg::logger::LogEntry;

class GTestLogger : public ::testing::Test
{
protected:
  void SetUp() override
  {
    m_path = "/tmp/gtest_logger_" + std::to_string(::getpid()) + ".sock";
    openServer();
    Logger::connectLogger("test", m_path);
  }
  void TearDown() override { closeServer(); }

  void openServer()
  {
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, m_path.c_str(), sizeof(addr.sun_path) - 1);
    m_fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    ASSERT_NE(m_fd, -1);
    ASSERT_EQ(::bind(m_fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)), 0);
    timeval timeout{};
    timeout.tv_sec = 3;
    ::setsockopt(m_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  }

  void closeServer()
  {
    ::close(m_fd);
    ::unlink(m_path.c_str());
  }

  auto receive() -> LogEntry
  {
    LogEntry entry;
    std::array<char, 4096> buffer{};
    const auto count = ::recv(m_fd, buffer.data(), buffer.size(), 0);
    EXPECT_GE(count, 0);
    EXPECT_TRUE(count >= 0 && entry.ParseFromArray(buffer.data(), static_cast<int>(count)));
    return entry;
  }

  // Returns the number of entries in queue
  static auto fillQueue() -> int
  {
    int count = 0;
    while (Logger::sendEntry({}) && count < 100000) {
      count++;
    }
    return count;
  }

protected:
  std::string m_path;
  int m_fd = -1;
};

TEST_F(GTestLogger, Message)
{
  Logger::sendLogWarn() << "value " << 1;

  const auto entry = receive();
  EXPECT_EQ(entry.app_name(), "test");
  EXPECT_EQ(entry.cpid(), static_cast<uint32_t>(::getpid()));
  EXPECT_EQ(entry.prio(), LogEntry::warn);
  EXPECT_EQ(entry.message(), "value 1");
  EXPECT_GT(entry.system_time_sec(), 0U);
  EXPECT_GT(entry.monotonic_time_sec(), 0U);
  EXPECT_LT(entry.system_time_usec(), 1000000U);
  EXPECT_LT(entry.monotonic_time_usec(), 1000000U);
}

TEST_F(GTestLogger, Entry)
{
  Logger::Entry entry;
  entry.message = "default";
  EXPECT_TRUE(Logger::sendEntry(entry));
  const auto first = receive();
  EXPECT_EQ(first.app_name(), "test");
  EXPECT_EQ(first.cpid(), static_cast<uint32_t>(::getpid()));
  EXPECT_EQ(first.prio(), LogEntry::info);
  EXPECT_GT(first.system_time_sec(), 0U);
  EXPECT_LT(first.system_time_usec(), 1000000U);
  EXPECT_LT(first.monotonic_time_usec(), 1000000U);

  entry.appName = "other";
  entry.cpid = 42;
  entry.type = Logger::Message::Type::Fatal;
  entry.message = "forwarded";
  entry.systemTimeSec = 100;
  entry.systemTimeUsec = 123456;
  entry.monotonicTimeSec = 10;
  entry.monotonicTimeUsec = 654321;
  EXPECT_TRUE(Logger::sendEntry(entry));
  const auto second = receive();
  EXPECT_EQ(second.app_name(), "other");
  EXPECT_EQ(second.cpid(), 42U);
  EXPECT_EQ(second.prio(), LogEntry::fatal);
  EXPECT_EQ(second.message(), "forwarded");
  EXPECT_EQ(second.system_time_sec(), 100U);
  EXPECT_EQ(second.system_time_usec(), 123456U);
  EXPECT_EQ(second.monotonic_time_sec(), 10U);
  EXPECT_EQ(second.monotonic_time_usec(), 654321U);
}

TEST_F(GTestLogger, QueueFull)
{
  const auto count = fillQueue();
  EXPECT_GT(count, 0);

  const auto start = steady_clock::now();
  EXPECT_FALSE(Logger::sendEntry({}, milliseconds(200)));
  EXPECT_GE(steady_clock::now() - start, milliseconds(200));

  std::thread reader([this, count]() {
    std::this_thread::sleep_for(milliseconds(100));
    for (int i = 0; i < count; i++) {
      receive();
    }
  });
  EXPECT_TRUE(Logger::sendEntry({}, milliseconds(3000)));
  reader.join();
}

TEST_F(GTestLogger, ServerRestart)
{
  closeServer();
  EXPECT_FALSE(Logger::sendEntry({}, milliseconds(3000)));
  openServer();
  EXPECT_TRUE(Logger::sendEntry({}));
}

auto main(int argc, char **argv) -> int
{
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
