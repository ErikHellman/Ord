// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
//
// The source of the programs here. tests/programs/make builds them.
extern "C" int from_outside(int);
#ifdef _WIN32
#define OUT __declspec(dllexport)
#else
#define OUT __attribute__((visibility("default")))
#endif
static __attribute__((noinline)) int hidden_helper(int a) {
    return a * 3;
}
namespace shapes {
OUT int area(int width, int height) {
    return hidden_helper(width) * height;
}
} // namespace shapes
extern "C" {
OUT int shown_number = 42;
OUT int plain_function(int a) {
    return from_outside(a) + shown_number;
}
}
