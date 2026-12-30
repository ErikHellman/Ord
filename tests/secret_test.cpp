// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// Passwords in a keyring that only this test has. secret_test.sh makes it, and never touches that
// of the user.
#include "remotes.h"

#include <gtest/gtest.h>

#include <cstdlib>

namespace ord {
namespace {

TEST(DesktopSecrets, KeepAndFindAPassword) {
    if (std::getenv("ORD_PRIVATE_KEYRING") == nullptr) { // NOLINT(concurrency-*)
        GTEST_SKIP() << "only in a keyring of its own";
    }
    const SecretStore store = desktop_secrets();
    EXPECT_EQ(store.find("password", "me@box"), std::nullopt);
    store.keep("password", "me@box", "wörd with space");
    store.keep("passphrase", "/home/me/.ssh/key", "sesame");
    EXPECT_EQ(store.find("password", "me@box"), "wörd with space");
    EXPECT_EQ(store.find("passphrase", "/home/me/.ssh/key"), "sesame");
    EXPECT_EQ(store.find("password", "me@other"), std::nullopt);
    store.keep("password", "me@box", "new");
    EXPECT_EQ(store.find("password", "me@box"), "new");
}

} // namespace
} // namespace ord
