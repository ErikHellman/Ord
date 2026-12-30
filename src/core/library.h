// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <initializer_list>
#include <string>

namespace ord {

// A library that loads at its first use, so that the launch does not pay for it, and Ord also works
// without it.
class Library {
public:
    // The first name that loads. A name without '/' is searched by the system.
    explicit Library(std::initializer_list<std::string> names);
    // Libraries that started threads or registered something must not go away, so none does.
    ~Library() = default;
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;

    explicit operator bool() const { return handle_ != nullptr && complete_; }
    // Sets `function`. Without it the library counts as missing.
    template <typename Function>
    void find(Function*& function, const char* name) {
        function = reinterpret_cast<Function*>(address(name)); // NOLINT(*-reinterpret-cast)
    }

private:
    void* address(const char* name);

    void* handle_ = nullptr;
    bool complete_ = true;
};

} // namespace ord
