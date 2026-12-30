// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/command_line.h"

#include "core/fields.h"
#include "core/remote_path.h"

#include <charconv>

namespace ord {
namespace {

constexpr std::string_view signature = "ORD2";
// More than any command line, so a wrong count cannot use up the memory.
constexpr std::size_t most_targets = 100'000;

// Takes ":12" from the end of the text.
std::size_t take_number(std::string_view& text) {
    const std::size_t colon = text.rfind(':');
    if (colon == std::string_view::npos || colon == 0 || colon + 1 == text.size()) {
        return 0;
    }
    std::size_t number = 0;
    const char* end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data() + colon + 1, end, number);
    if (error != std::errc() || stop != end || number == 0) {
        return 0;
    }
    text = text.substr(0, colon);
    return number;
}

// A file with exactly this name comes first, also if the name ends like a line number.
Target target_of(std::string_view argument, const std::filesystem::path& folder) {
    std::error_code error;
    Target target;
    if (!std::filesystem::exists(folder / argument, error)) {
        std::string_view name = argument;
        const std::size_t last = take_number(name);
        const std::size_t before = last != 0 ? take_number(name) : 0;
        target.line = before != 0 ? before : last;
        target.column = before != 0 ? last : 0;
        argument = name;
        if (const auto place = parse_remote(argument)) {
            target.file = place->file();
            return target;
        }
    }
    target.file = (folder / argument).lexically_normal();
    if (!target.file.has_filename() && target.file != target.file.root_path()) {
        target.file = target.file.parent_path(); // "folder/"
    }
    return target;
}

} // namespace

constinit const std::string_view command_line_help = R"(Usage: ord [options] [file or folder…]

  ord notes.md todo.txt     open files as tabs in the front window
  ord main.cpp:42:5         open at line 42, column 5 (or only :42)
  ord ~/project             open a folder in its own window, with its files in a sidebar
  ord myhost:/etc/hosts     open a file or a folder of a host, through ssh
  ord new.md                a file that does not exist opens empty, and a save creates it
  git diff | ord -          open the output of another program in a new tab
  journalctl -f | ord -     follow output that goes on

Options:
  -n, --new-window   open in a new window
  -w, --wait         wait until the tabs are closed, for example as the editor of git
  --light, --dark    use these colors (only when Ord starts)
  --separate         start a new Ord, also if one runs already
  --                 all text after this is a file name
  -v, --version      show the version
  -h, --help         show this help
)";

std::string OpenRequest::encode() const {
    std::string out(signature);
    put_field(out, new_window ? "1" : "0");
    put_field(out, wait ? "1" : "0");
    put_field(out, activation_token);
    put_field(out, text ? "1" : "0");
    put_field(out, text.value_or(std::string()));
    put_field(out, stream.native());
    put_field(out, std::to_string(targets.size()));
    for (const Target& target : targets) {
        put_field(out, target.file.native());
        put_field(out, std::to_string(target.line));
        put_field(out, std::to_string(target.column));
    }
    return out;
}

std::optional<OpenRequest> OpenRequest::decode(std::string_view bytes) {
    if (!bytes.starts_with(signature)) {
        return std::nullopt;
    }
    FieldReader reader(bytes.substr(signature.size()));
    OpenRequest request;
    request.new_window = reader.number() != 0;
    request.wait = reader.number() != 0;
    request.activation_token = reader.field();
    const bool has_text = reader.number() != 0;
    const std::string_view text = reader.field();
    if (has_text) {
        request.text = std::string(text);
    }
    request.stream = std::string(reader.field());
    const std::size_t count = reader.number();
    if (count > most_targets) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < count && reader.valid; ++i) {
        Target target;
        target.file = std::string(reader.field());
        target.line = reader.number();
        target.column = reader.number();
        reader.valid = reader.valid && is_anywhere(target.file);
        request.targets.push_back(std::move(target));
    }
    return reader.valid && reader.at_end() ? std::optional(std::move(request)) : std::nullopt;
}

CommandLine parse_command_line(std::span<const char* const> arguments,
                               const std::filesystem::path& folder) {
    CommandLine line;
    bool only_files = false;
    for (const std::string_view argument : arguments) {
        if (only_files || !argument.starts_with('-')) {
            if (argument.empty()) {
                line.error = "A file name is empty";
                return line;
            }
            line.request.targets.push_back(target_of(argument, folder));
        } else if (argument == "--") {
            only_files = true;
        } else if (argument == "-") {
            line.read_input = true;
        } else if (argument == "-n" || argument == "--new-window") {
            line.request.new_window = true;
        } else if (argument == "-w" || argument == "--wait") {
            line.request.wait = true;
        } else if (argument == "-nw" || argument == "-wn") {
            line.request.new_window = true;
            line.request.wait = true;
        } else if (argument == "-v" || argument == "--version") {
            line.version = true;
        } else if (argument == "-h" || argument == "--help") {
            line.help = true;
        } else if (argument == "--light" || argument == "--dark") {
            line.dark = argument == "--dark";
        } else if (argument == "--separate") {
            line.separate = true;
        } else {
            line.error = "Unknown option: ";
            line.error += argument;
            return line;
        }
    }
    return line;
}

} // namespace ord
