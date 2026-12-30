// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#ifdef _WIN32
__declspec(dllexport)
#endif
int from_outside(int a) {
    return a + 1;
}
