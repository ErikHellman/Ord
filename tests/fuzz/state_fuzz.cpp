// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// The files that Ord writes for itself may be damaged, and a request can come from any program of
// the user.
#include "core/command_line.h"
#include "core/places.h"
#include "core/recovery.h"
#include "fuzz.h"

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const fuzz::Folder folder;
    fuzz::Input input(data, size);
    switch (input.byte() % 3) {
    case 0:
        if (const auto request = ord::OpenRequest::decode(input.rest())) {
            const auto again = ord::OpenRequest::decode(request->encode());
            fuzz::check(again == request);
        }
        break;
    case 1: {
        const ord::RecoveryStore store(folder.path());
        folder.write("1-1.copy", input.rest());
        for (const std::string& id : store.ids()) {
            if (const auto copy = store.read(id)) {
                fuzz::check(copy->caret <= copy->text.size());
            }
        }
        break;
    }
    default: {
        folder.write("places", input.rest());
        ord::Places places(folder.path() / "places");
        places.find("/a");
        const ord::Place place{.anchor = 1, .caret = 2, .top = 3};
        places.set("/a", place);
        fuzz::check(places.save());
        fuzz::check(ord::Places(folder.path() / "places").find("/a") == place);
        break;
    }
    }
    return 0;
}
