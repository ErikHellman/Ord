// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/midi.h"
#include "fuzz.h"

#include <cmath>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const auto midi = ord::read_midi(fuzz::Input(data, size).rest());
    if (!midi) {
        return 0;
    }
    fuzz::check(std::isfinite(midi->seconds) && midi->seconds >= 0);
    fuzz::check(!midi->tempos.empty() && midi->tempos[0].tick == 0);
    for (const double part : {0.0, 0.3, 1.0}) {
        fuzz::check(midi->tick_at(midi->seconds * part) <= midi->ticks);
    }
    return 0;
}
