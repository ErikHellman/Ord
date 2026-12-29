// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QtClassHelperMacros>

#include <memory>

class QQuickWindow;

namespace ord {

class EditorView;

// Drives the real window for the benchmarks in bench/. Active only when ORD_BENCH
// names a scenario: startup, typing, scrolling, idle or frame. Results go to stderr.
class BenchDriver {
public:
    static std::unique_ptr<BenchDriver> create(QQuickWindow* window, EditorView* editor);
    virtual ~BenchDriver() = default;

protected:
    BenchDriver() = default;
    Q_DISABLE_COPY_MOVE(BenchDriver)
};

} // namespace ord
