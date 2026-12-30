// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// Edits against a plain string, with undo, and the commands that change text.
#include "core/edit_commands.h"
#include "core/language.h"
#include "core/markdown_edit.h"
#include "core/text_buffer.h"
#include "fuzz.h"

#include <algorithm>
#include <optional>
#include <vector>

namespace {

// Edits of a plan must be in the text, ascending and without overlap.
void run(ord::TextBuffer& buffer, std::string& model, const ord::EditPlan& plan) {
    const std::vector<ord::Edit> edits = plan.edits();
    std::size_t end = 0;
    for (const ord::Edit& edit : edits) {
        fuzz::check(edit.offset >= end && edit.offset + edit.removed <= model.size());
        end = edit.offset + edit.removed;
    }
    for (auto edit = edits.rbegin(); edit != edits.rend(); ++edit) {
        model.replace(edit->offset, edit->removed, edit->inserted);
    }
    if (!edits.empty()) {
        buffer.edit(edits);
    }
    for (const ord::Selection& selection : plan.after) {
        fuzz::check(std::max(selection.anchor, selection.caret) <= model.size());
    }
}

} // namespace

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    fuzz::Input input(data, size);
    std::string model(input.bytes(input.number(400)));
    const std::string first = model;
    ord::TextBuffer buffer{ord::Text(model)};
    const ord::Language& markdown = *ord::language_by_id("markdown");
    const ord::Language& cpp = *ord::language_by_id("cpp");
    for (int step = 0; step < 40 && !input.empty(); ++step) {
        const std::uint8_t action = input.byte() % 11;
        std::vector<std::size_t> places;
        for (std::size_t count = (input.byte() % 3 + 1) * 2; count > 0; --count) {
            places.push_back(input.number(model.size()));
        }
        std::ranges::sort(places);
        places.erase(std::ranges::unique(places).begin(), places.end());
        ord::Selections selections;
        for (std::size_t i = 0; i < places.size(); i += 2) {
            selections.push_back(
                {.anchor = places[i], .caret = places[std::min(i + 1, places.size() - 1)]});
        }
        const ord::Indentation indentation{.tabs = action % 2 == 0, .width = input.byte() % 8 + 1};
        const ord::Text text = buffer.text();
        std::optional<ord::EditPlan> plan;
        switch (action) {
        case 0:
            plan = ord::indent(text, selections, indentation);
            break;
        case 1:
            plan = ord::shift_lines(text, selections, indentation, input.byte() % 2 == 0);
            break;
        case 2:
            plan = ord::toggle_comment(text, selections, input.byte() % 2 == 0 ? cpp : markdown);
            break;
        case 3:
            plan = ord::new_line(text, selections, indentation, cpp);
            break;
        case 4:
            plan = ord::markdown::new_line(text, selections, indentation, markdown);
            break;
        case 5:
            plan = ord::markdown::nest(text, selections, input.byte() % 2 == 0);
            break;
        case 6:
            plan = ord::markdown::remove_marker(text, selections);
            break;
        case 7:
            plan = ord::markdown::paste_link(text, selections, "https://example.org");
            break;
        case 8:
            if (buffer.undo()) {
                model = buffer.text().str();
            }
            break;
        case 9:
            if (buffer.redo()) {
                model = buffer.text().str();
            }
            break;
        default: {
            const std::string inserted(input.bytes(input.byte() % 40));
            buffer.replace(places.front(), places.back() - places.front(), inserted);
            model.replace(places.front(), places.back() - places.front(), inserted);
        }
        }
        if (plan) {
            run(buffer, model, *plan);
        }
        fuzz::check(buffer.text().str() == model);
    }
    while (buffer.undo()) {
    }
    fuzz::check(buffer.text().str() == first);
    return 0;
}
