// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "instance.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>

#include <cstdlib>
#include <future>

namespace ord {
namespace {

using namespace std::chrono_literals;

class InstanceTest : public testing::Test {
protected:
    void SetUp() override {
        std::string name = "/tmp/ord-test-XXXXXX"; // the path of a socket must be short
        folder = ::mkdtemp(name.data());
        socket = folder / "ord";
    }
    void TearDown() override { std::filesystem::remove_all(folder); }

    static std::optional<int> result(std::future<std::optional<int>>& future) {
        QElapsedTimer time;
        time.start();
        while (future.wait_for(1ms) != std::future_status::ready && time.elapsed() < 5000) {
            QCoreApplication::processEvents();
        }
        return future.get();
    }

    std::filesystem::path folder;
    std::filesystem::path socket;
};

TEST_F(InstanceTest, OnlyOneRuns) {
    EXPECT_FALSE(Instance::forward(socket, {}));
    auto first = Instance::claim(socket);
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(Instance::claim(socket), nullptr);
    first.reset();
    EXPECT_FALSE(std::filesystem::exists(socket));
    EXPECT_NE(Instance::claim(socket), nullptr);
}

TEST_F(InstanceTest, GetsTheRequestOfAnother) {
    const auto instance = Instance::claim(socket);
    ASSERT_NE(instance, nullptr);
    OpenRequest got;
    instance->listen([&](const OpenRequest& request, const std::shared_ptr<Caller>& /*caller*/) {
        got = request;
    });
    // Longer than what a socket takes at a time
    const OpenRequest request{.targets = {{.file = "/a", .line = 4}},
                              .text = std::string(3'000'000, 'x')};
    auto exit_code =
        std::async(std::launch::async, [&] { return Instance::forward(socket, request); });
    EXPECT_EQ(result(exit_code), 0);
    EXPECT_EQ(got, request);
}

TEST_F(InstanceTest, WaitsUntilTheTabsClose) {
    const auto instance = Instance::claim(socket);
    ASSERT_NE(instance, nullptr);
    std::shared_ptr<Caller> held;
    instance->listen(
        [&](const OpenRequest& /*request*/, std::shared_ptr<Caller> caller) { held = caller; });
    auto exit_code =
        std::async(std::launch::async, [&] { return Instance::forward(socket, {.wait = true}); });
    QElapsedTimer time;
    time.start();
    while (held == nullptr && time.elapsed() < 5000) {
        QCoreApplication::processEvents();
    }
    EXPECT_EQ(exit_code.wait_for(50ms), std::future_status::timeout);
    held.reset();
    EXPECT_EQ(result(exit_code), 0);
}

} // namespace
} // namespace ord
