// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// ssh starts this program when it has a question. Ord asks it, and this program writes the answer.
#include "core/ssh_question.h"

#include <cstdlib>

int main(int count, char** arguments) {
    // NOLINTBEGIN(concurrency-mt-unsafe): there is one thread.
    const char* const hint = std::getenv("SSH_ASKPASS_PROMPT");
    return ord::ask_through_socket(std::getenv("ORD_ASK"), count > 1 ? arguments[1] : "",
                                   hint != nullptr ? hint : "");
    // NOLINTEND(concurrency-mt-unsafe)
}
