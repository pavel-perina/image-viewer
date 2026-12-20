#include "core/util/file_groups.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace iv {

namespace {

constexpr std::array<std::string_view, 25> kRawExtensions = {
    "3fr", "arw", "cr2", "cr3", "crw", "dcr", "dng", "erf", "iiq", "kdc", "mos", "mrw",
    "nef", "nrw", "orf", "ori", "pef", "raf", "raw", "rw2", "rwl", "sr2", "srf", "srw", "x3f"};

std::string lower(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return result;
}

std::string_view extensionOf(std::string_view name) {
    const std::string_view stem = fileStem(name);
    return stem.size() == name.size() ? std::string_view() : name.substr(stem.size() + 1);
}

bool isRawExtension(std::string_view lowered) { return std::ranges::find(kRawExtensions, lowered) != kRawExtensions.end(); }

bool isJpegExtension(std::string_view lowered) { return lowered == "jpg" || lowered == "jpeg" || lowered == "jpe"; }

struct Name {
    std::string full;  // in lower case, as are the parts
    std::string_view stem;
    std::string_view extension;
    bool raw = false;
    bool jpeg = false;
    bool jxl = false;  // what a JPEG becomes when converted without loss
    bool readable = false;
    bool isPicture() const { return raw || readable; }
};

}  // namespace

std::string_view fileStem(std::string_view name) {
    const std::size_t dot = name.rfind('.');
    return dot == std::string_view::npos || dot == 0 ? name : name.substr(0, dot);
}

bool isRawFileName(std::string_view name) { return isRawExtension(lower(extensionOf(name))); }

std::optional<std::string> withNewStem(std::string_view name, std::string_view stem, std::string_view newStem) {
    if (name.size() < stem.size() || lower(name.substr(0, stem.size())) != lower(stem)) {
        return std::nullopt;
    }
    return std::string(newStem).append(name.substr(stem.size()));
}

std::vector<FileGroup> groupFiles(std::span<const std::string> names, const GroupingOptions& options) {
    // Sized once, as the parts point into the strings.
    std::vector<Name> files(names.size());
    std::vector<std::size_t> pictures;
    std::vector<std::pair<std::size_t, const CompanionRule*>> candidates;
    for (std::size_t i = 0; i < names.size(); ++i) {
        Name& file = files[i];
        file.full = lower(names[i]);
        file.stem = fileStem(file.full);
        file.extension = extensionOf(file.full);
        file.raw = isRawExtension(file.extension);
        file.jpeg = isJpegExtension(file.extension);
        file.jxl = file.extension == "jxl";
        file.readable = std::ranges::find(options.readable, file.extension) != options.readable.end();
        const auto rule = std::ranges::find(options.companions, file.extension, &CompanionRule::extension);
        if (rule != options.companions.end()) {
            candidates.emplace_back(i, &*rule);
        } else if (file.isPicture()) {
            pictures.push_back(i);
        }
    }

    // The order within a stem: what is joined is shown by its first, and the first RAW, else JPEG,
    // else JPEG XL, else by name, gets a companion that several could claim.
    std::unordered_map<std::string_view, std::vector<std::size_t>> byStem;
    std::unordered_map<std::string, std::size_t> byJoined;
    std::unordered_map<std::string_view, std::size_t> byName;
    for (const std::size_t i : pictures) {
        byStem[files[i].stem].push_back(i);
        byName.emplace(files[i].full, i);
        for (const char separator : {'_', '-'}) {
            byJoined.emplace(std::string(files[i].stem).append(1, separator).append(files[i].extension), i);
        }
    }
    for (auto& [stem, members] : byStem) {
        std::ranges::sort(members, {}, [&](std::size_t i) {
            return std::tuple(!files[i].raw, !files[i].jpeg, !files[i].jxl, std::string_view(files[i].full), i);
        });
    }

    std::vector<std::vector<FileGroup::Companion>> companionsOf(files.size());  // by picture
    const auto claim = [&](std::size_t file, const CompanionRule& rule) {
        const std::string_view stem = files[file].stem;
        if (const auto named = byName.find(stem); rule.afterName && named != byName.end()) {
            companionsOf[named->second].push_back({file, named->second});
            return true;
        }
        if (const auto joined = byJoined.find(std::string(stem)); rule.afterJoined && joined != byJoined.end()) {
            companionsOf[joined->second].push_back({file, joined->second});
            return true;
        }
        if (const auto same = byStem.find(stem); rule.afterStem && same != byStem.end()) {
            companionsOf[same->second.front()].push_back({file, std::nullopt});
            return true;
        }
        return false;
    };
    for (const auto& [file, rule] : candidates) {
        // Some extensions are of companions and of pictures both.
        if (!claim(file, *rule) && files[file].isPicture()) {
            pictures.push_back(file);
        }
    }

    std::vector<bool> taken(files.size(), false);
    std::vector<FileGroup> groups;
    for (const std::size_t i : pictures) {
        if (taken[i]) {
            continue;
        }
        FileGroup group{{i}, {}};
        const auto same = byStem.find(files[i].stem);
        if (options.joinRawAndJpeg && (files[i].raw || files[i].jpeg || files[i].jxl) && same != byStem.end() &&
            files[same->second.front()].raw) {
            // Every RAW, and the first JPEG, or JPEG XL without one: another is a different picture.
            std::vector<std::size_t> joined;
            bool hasFinished = false;
            for (const std::size_t member : same->second) {
                const bool finished = files[member].jpeg || files[member].jxl;
                if (files[member].raw || (finished && !hasFinished)) {
                    hasFinished = hasFinished || finished;
                    joined.push_back(member);
                }
            }
            if (std::ranges::find(joined, i) != joined.end()) {
                group.pictures = std::move(joined);
                std::ranges::stable_sort(group.pictures, {}, [&](std::size_t member) {
                    return std::tuple(!files[member].readable, files[member].raw);
                });
            }
        }
        for (const std::size_t member : group.pictures) {
            taken[member] = true;
            std::ranges::copy(companionsOf[member], std::back_inserter(group.companions));
        }
        std::ranges::sort(group.companions, {}, &FileGroup::Companion::file);
        groups.push_back(std::move(group));
    }
    std::ranges::sort(groups, {}, [](const FileGroup& group) { return group.pictures.front(); });
    return groups;
}

}  // namespace iv
