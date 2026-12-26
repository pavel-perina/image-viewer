#include "core/util/output_names.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace iv {

namespace {

enum class Part { Name, Year, Month, Day, Hour, Minute, Second, Counter };

// In the order of Part.
constexpr std::array<std::string_view, 8> kParts = {"name", "year", "month", "day", "hour", "minute", "second", "counter"};

// Where each stands in "YYYY-MM-DD HH:MM:SS".
struct TimeField {
    std::size_t at;
    std::size_t length;
};
constexpr std::array<TimeField, 6> kTimeFields = {{{0, 4}, {5, 2}, {8, 2}, {11, 2}, {14, 2}, {17, 2}}};

constexpr std::string_view kForbidden = "/\\<>:\"|?*";
// Of every common file system, in bytes or in units no longer than them.
constexpr std::size_t kMaxNameLength = 255;

bool isTime(Part part) { return part != Part::Name && part != Part::Counter; }

bool isForbidden(char c) { return static_cast<unsigned char>(c) < 0x20 || kForbidden.contains(c); }

struct Piece {
    std::string text;  // when it is no part
    std::optional<Part> part;
};

struct Parsed {
    std::vector<Piece> pieces;
    std::string problem;
};

Parsed parse(std::string_view pattern) {
    Parsed parsed;
    std::string text;
    const auto endText = [&] {
        if (!text.empty()) {
            parsed.pieces.push_back({std::exchange(text, {}), {}});
        }
    };
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        const char c = pattern[i];
        if ((c == '{' || c == '}') && pattern.substr(i + 1).starts_with(c)) {
            text += c;
            ++i;
        } else if (c == '{') {
            const std::size_t end = pattern.find('}', i);
            if (end == std::string_view::npos) {
                parsed.problem = "A { has no } after it.";
                return parsed;
            }
            const std::string_view name = pattern.substr(i + 1, end - i - 1);
            const auto found = std::ranges::find(kParts, name);
            if (found == kParts.end()) {
                parsed.problem = std::format("There is no part {{{}}}.", name);
                return parsed;
            }
            endText();
            parsed.pieces.push_back({{}, static_cast<Part>(found - kParts.begin())});
            i = end;
        } else if (c == '}') {
            parsed.problem = "A } has no { before it.";
            return parsed;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            parsed.problem = "The name cannot contain control characters.";
            return parsed;
        } else if (isForbidden(c)) {
            parsed.problem = std::format("The name cannot contain {}", c);
            return parsed;
        } else {
            text += c;
        }
    }
    endText();
    if (std::ranges::all_of(parsed.pieces, [](const Piece& piece) { return !piece.part && piece.text.find_first_not_of(' ') == std::string::npos; })) {
        parsed.problem = "The name is empty.";
    }
    return parsed;
}

bool usesTime(const std::vector<Piece>& pieces) {
    return std::ranges::any_of(pieces, [](const Piece& piece) { return piece.part && isTime(*piece.part); });
}

std::string expand(const std::vector<Piece>& pieces, const NamedSource& source, int counter, int digits) {
    std::string name;
    for (const Piece& piece : pieces) {
        if (!piece.part) {
            name += piece.text;
        } else if (*piece.part == Part::Name) {
            // An original on Linux may be named with what other systems refuse.
            for (const char c : source.stem) {
                name += isForbidden(c) ? '_' : c;
            }
        } else if (*piece.part == Part::Counter) {
            name += std::format("{:0{}}", counter, std::clamp(digits, 1, 9));
        } else {
            const TimeField& field = kTimeFields[static_cast<std::size_t>(*piece.part) - static_cast<std::size_t>(Part::Year)];
            name += source.time.substr(field.at, field.length);
        }
    }
    return name;
}

// Windows takes these for devices, whatever extension follows.
bool isReserved(std::string_view stem) {
    const std::string key = asciiNameKey(stem.substr(0, stem.find('.')));
    if (key == "con" || key == "prn" || key == "aux" || key == "nul") {
        return true;
    }
    return key.size() == 4 && (key.starts_with("com") || key.starts_with("lpt")) && key[3] >= '1' && key[3] <= '9';
}

}  // namespace

std::span<const std::string_view> namingParts() { return kParts; }

std::optional<std::string> patternProblem(std::string_view pattern) {
    Parsed parsed = parse(pattern);
    return parsed.problem.empty() ? std::nullopt : std::optional(std::move(parsed.problem));
}

bool patternUsesTime(std::string_view pattern) { return usesTime(parse(pattern).pieces); }

std::string asciiNameKey(std::string_view name) {
    std::string key(name);
    for (char& c : key) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return key;
}

std::vector<OutputName> outputNames(std::span<const NamedSource> sources, const NamingRule& rule, std::span<const std::string> existing,
                                    std::span<const std::string> originals, const NameKey& key) {
    const std::vector<Piece> pieces = parse(rule.pattern).pieces;
    const bool timed = usesTime(pieces);
    std::unordered_set<std::string> inFolder;
    for (const std::string& name : existing) {
        inFolder.insert(key(name));
    }
    std::unordered_set<std::string> read;
    for (const std::string& name : originals) {
        read.insert(key(name));
    }

    std::vector<OutputName> names;
    names.reserve(sources.size());
    std::unordered_map<std::string, std::size_t> taken;  // by the batch, with the first to take it
    int counter = rule.counterStart;
    for (const NamedSource& source : sources) {
        OutputName& output = names.emplace_back();
        const int number = counter++;  // a source with a problem keeps its number, so the rest do not move
        if (timed && source.time.size() < 19) {
            output.problem = NameProblem::NoTime;
            continue;
        }
        const std::string stem = expand(pieces, source, number, rule.counterDigits);
        output.name = stem + '.' + source.extension;
        std::string own = key(output.name);
        if (rule.numberTaken) {
            for (int i = 1; inFolder.contains(own) || read.contains(own) || taken.contains(own); ++i) {
                output.name = std::format("{} ({}).{}", stem, i, source.extension);
                own = key(output.name);
            }
        }
        if (output.name.size() > kMaxNameLength || isReserved(stem)) {
            output.problem = NameProblem::Unusable;
        } else if (read.contains(own)) {
            output.problem = NameProblem::Original;
        } else if (inFolder.contains(own)) {
            output.problem = NameProblem::Exists;
        }
        const auto [first, isFirst] = taken.try_emplace(std::move(own), names.size() - 1);
        if (!isFirst) {
            // Every one of them is marked, as any may be the one to change.
            for (OutputName* shared : {&names[first->second], &output}) {
                if (shared->problem == NameProblem::None) {
                    shared->problem = NameProblem::Shared;
                }
            }
        }
    }
    return names;
}

}  // namespace iv
