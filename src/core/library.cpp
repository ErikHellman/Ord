// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "library.h"

#include <dlfcn.h>

namespace ord {

Library::Library(std::initializer_list<std::string> names) {
    for (const std::string& name : names) {
        handle_ = dlopen(name.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (handle_ != nullptr) {
            return;
        }
    }
}

// Libraries that started threads or registered something must not go away, so none does.
Library::~Library() = default;

void* Library::address(const char* name) {
    void* const found = handle_ != nullptr ? dlsym(handle_, name) : nullptr;
    complete_ = complete_ && found != nullptr;
    return found;
}

} // namespace ord
