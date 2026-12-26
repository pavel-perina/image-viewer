#pragma once

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace iv {

// Names for the files a batch writes, from a pattern, and which of them cannot be used. By names
// alone, without looking at the disk, so that all of it can be shown before anything is written.

// A pattern is text with parts in braces, such as "{year}-{month}-{day} {name}": name (that of the
// original without its extension), year, month, day, hour, minute, second and counter. Doubled
// braces stand for themselves. The extension comes from the format and is not in the pattern.
struct NamingRule {
    std::string pattern = "{name}";
    int counterStart = 1;
    int counterDigits = 3;     // at least; longer numbers keep all of theirs
    bool numberTaken = false;  // " (1)" and so on after a name already taken
};

// The parts a pattern may use, for buttons that insert them.
std::span<const std::string_view> namingParts();

// Why a pattern cannot be used, for the user, or nothing. Characters that Windows and memory cards
// refuse are refused on every system, as what is exported often goes there.
std::optional<std::string> patternProblem(std::string_view pattern);

// Whether it uses the time, for which the photos have to be read.
bool patternUsesTime(std::string_view pattern);

struct NamedSource {
    std::string stem;       // of the original
    std::string time;       // "YYYY-MM-DD HH:MM:SS", empty if not known
    std::string extension;  // of the new file, without the dot
};

enum class NameProblem {
    None,
    Shared,    // others in the batch get the same name
    Exists,    // a file of that name is in the folder
    Original,  // and it is one of the originals
    NoTime,    // the pattern uses the time, and it is not known
    Unusable,  // too long, or reserved by Windows
};

struct OutputName {
    std::string name;  // with its extension; empty with NoTime
    NameProblem problem = NameProblem::None;
};

// Turns a name into what a file system that ignores case compares. Core knows only the letters
// A to Z; the interface gives one that knows all.
using NameKey = std::function<std::string(std::string_view)>;
std::string asciiNameKey(std::string_view name);

// One name per source, in their order, which is that of the counter. Existing holds the names in
// the folder to be written to, and originals those of them the batch reads. Names that differ only
// in case count as the same on every system. Nothing may be written while any has a problem. The
// pattern must be without one of its own.
std::vector<OutputName> outputNames(std::span<const NamedSource> sources, const NamingRule& rule, std::span<const std::string> existing,
                                    std::span<const std::string> originals, const NameKey& key = asciiNameKey);

}  // namespace iv
