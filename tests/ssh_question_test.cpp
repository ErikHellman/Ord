// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/ssh_question.h"

#include <gtest/gtest.h>

namespace ord {
namespace {

using Kind = SshQuestion::Kind;

TEST(SshQuestion, ReadsANewHost) {
    const SshQuestion question = read_ssh_question(
        "The authenticity of host '[127.0.0.1]:2222 ([127.0.0.1]:2222)' can't be established.\n"
        "ED25519 key fingerprint is SHA256:abcDEF123+/x.\n"
        "This key is not known by any other names.\n"
        "Are you sure you want to continue connecting (yes/no/[fingerprint])? ",
        "");
    EXPECT_EQ(question.kind, Kind::NewHost);
    EXPECT_EQ(question.subject, "[127.0.0.1]:2222 ([127.0.0.1]:2222)");
    EXPECT_EQ(question.key_type, "ED25519");
    EXPECT_EQ(question.fingerprint, "SHA256:abcDEF123+/x");
    EXPECT_FALSE(question.can_keep());
}

TEST(SshQuestion, KnowsWhatCanBeKept) {
    const auto of = [](const char* text, const char* hint = "") {
        return read_ssh_question(text, hint);
    };
    EXPECT_EQ(of("me@box's password: ").kind, Kind::Password);
    EXPECT_EQ(of("me@box's password: ").subject, "me@box");
    EXPECT_EQ(of("(me@box) Password: ").kind, Kind::Password);
    EXPECT_EQ(of("(me@box) Password: ").subject, "me@box");
    EXPECT_EQ(of("Enter passphrase for key '/home/me/.ssh/id': ").kind, Kind::Passphrase);
    EXPECT_EQ(of("Enter passphrase for key '/home/me/.ssh/id': ").subject, "/home/me/.ssh/id");
    for (const char* code : {"(me@box) Verification code: ", "(me@box) One-time password (OATH): ",
                             "Enter PIN for ED25519-SK key /x: ", "Something new: ", ""}) {
        EXPECT_EQ(of(code).kind, Kind::Code) << code;
        EXPECT_FALSE(of(code).can_keep());
    }
    EXPECT_EQ(of("(me@box) Password for one-time use: ").kind, Kind::Code);
    EXPECT_EQ(of("Accept updated hostkeys? (yes/no): ").kind, Kind::Confirm);
    EXPECT_EQ(of("Allow use of key x?", "confirm").kind, Kind::Confirm);
    EXPECT_EQ(of("Confirm user presence for key ED25519-SK", "none").kind, Kind::Notice);
}

} // namespace
} // namespace ord
