// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "worker.h"

#include <QCoreApplication>
#include <QPointer>

#include <functional>
#include <memory>
#include <stop_token>
#include <type_traits>
#include <utility>

namespace ord {

// Work of an object on a thread of its own, of which only the newest counts. When the object goes
// away, what still runs is asked to stop, and the object waits for it.
class Background {
public:
    ~Background() { stop(); }

    // What runs now does not come to its end.
    void stop() { stop_.request_stop(); }

    // Runs `work(stop)` there and then `then(result)` on the thread of `owner`.
    template <typename Work, typename Then>
    void run(QObject* owner, Work work, Then then) {
        stop_.request_stop();
        stop_ = std::stop_source();
        worker_.run([owner = QPointer<QObject>(owner), stop = stop_.get_token(),
                     work = std::move(work), then = std::move(then)] mutable {
            if (stop.stop_requested()) {
                return;
            }
            auto result = std::make_shared<std::invoke_result_t<Work, std::stop_token>>(work(stop));
            QMetaObject::invokeMethod(QCoreApplication::instance(),
                                      [owner, stop, result, then = std::move(then)] mutable {
                                          if (owner != nullptr && !stop.stop_requested()) {
                                              then(std::move(*result));
                                          }
                                      });
        });
    }

private:
    std::stop_source stop_;
    Worker worker_;
};

} // namespace ord
