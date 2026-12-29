// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <thread>

namespace ord {

// Does slow, independent parts of the Qt startup early on threads of their own:
// loading the graphics driver and reading the font configuration. Qt finds them done
// when it gets there, or waits for the rest. Nothing depends on the result.
class WarmUp {
public:
    WarmUp();

private:
    std::jthread fonts_;
    std::jthread graphics_;
};

} // namespace ord
