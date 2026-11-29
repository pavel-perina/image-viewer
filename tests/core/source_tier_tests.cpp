// Which UI files may be reused elsewhere, kept so by reading the sources. The lists are in
// source_tiers.txt; the tiers are in src/README.md, and why in doc/design/decisions.md.
//
// A text check rather than the compiler's, so that it needs no build of its own: a type named
// only in a string can fool it, which is accepted.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

const fs::path kSource = fs::path(IV_SOURCE_DIR) / "src";

enum class Tier { kit, reusable, app };

std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

struct Lists {
    std::map<std::string, Tier> tiers;  // by file name; a file not in it is the program's
    std::vector<std::string> problems;
};

Lists readLists() {
    Lists lists;
    std::ifstream in(fs::path(IV_SOURCE_DIR) / "tests" / "source_tiers.txt");
    std::string line;
    Tier section = Tier::app;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        if (line == "[kit]") section = Tier::kit;
        else if (line == "[reusable]") section = Tier::reusable;
        else if (section == Tier::app) lists.problems.push_back(line + " is outside a section");
        else if (!lists.tiers.emplace(line, section).second) lists.problems.push_back(line + " is listed twice");
    }
    return lists;
}

// Every UI file by its name: the C++ and QML of the program's own libraries.
std::map<std::string, fs::path> uiFiles() {
    std::map<std::string, fs::path> files;
    for (const char* root : {"ui", "kit"}) {
        if (!fs::exists(kSource / root)) continue;
        for (const auto& entry : fs::recursive_directory_iterator(kSource / root)) {
            const fs::path& path = entry.path();
            const std::string extension = path.extension().string();
            // The controls' style is a module of its own, below the program's.
            if (*fs::relative(path, kSource).begin() == "ui" && *std::next(fs::relative(path, kSource).begin()) == "controls") continue;
            if (extension == ".h" || extension == ".cpp" || extension == ".qml") files.emplace(path.filename().string(), path);
        }
    }
    return files;
}

std::string withoutComments(const std::string& text) {
    static const std::regex comments(R"(//[^\n]*|/\*[\s\S]*?\*/)");
    return std::regex_replace(text, comments, "");
}

// The QML types of the program's libraries, by the file that defines them: a QML file by its
// name, a C++ class by QML_ELEMENT, QML_NAMED_ELEMENT or QML_SINGLETON in its header.
std::map<std::string, std::string> qmlTypes(const std::map<std::string, fs::path>& files) {
    std::map<std::string, std::string> types;
    static const std::regex named(R"(QML_NAMED_ELEMENT\((\w+)\))");
    static const std::regex classes(R"(class\s+(\w+)\s*(?:final\s*)?:[^{]*\{([\s\S]*?)\n\};)");
    for (const auto& [name, path] : files) {
        if (path.extension() == ".qml") {
            types[path.stem().string()] = name;
        } else if (path.extension() == ".h") {
            const std::string text = withoutComments(readFile(path));
            for (std::sregex_iterator it(text.begin(), text.end(), classes), end; it != end; ++it) {
                const std::string body = (*it)[2];
                std::smatch match;
                if (std::regex_search(body, match, named)) types[match[1]] = name;
                else if (body.find("QML_ELEMENT") != std::string::npos || body.find("QML_SINGLETON") != std::string::npos) types[(*it)[1]] = name;
            }
        }
    }
    return types;
}

bool allowed(Tier user, Tier used) { return used == Tier::kit || (user == Tier::reusable && used == Tier::reusable); }

const char* tierName(Tier tier) { return tier == Tier::kit ? "kit" : tier == Tier::reusable ? "reusable" : "the program"; }

// The file names of core's small helpers, the only part of core the kit may use.
const std::set<std::string> kCoreHelpers{"fuzzy_match.h", "font_families.h", "palette.h", "color_choice.h"};

}  // namespace

// Why: a file is reusable only while it uses nothing of the program (Preferences, the window,
// its dialogs), and kit only while it uses nothing of image viewing either. Nothing else holds
// this before the files go into libraries of their own, and inside iv_ui nothing ever will.
// Input: source_tiers.txt and the sources. Source of truth: each listed file's includes of the
// program's headers and the program's QML types it names.
TEST(SourceTiers, ListedFilesUseNothingAboveTheirTier) {
    const Lists lists = readLists();
    for (const std::string& problem : lists.problems) ADD_FAILURE() << "source_tiers.txt: " << problem;
    const auto files = uiFiles();
    const auto types = qmlTypes(files);
    ASSERT_FALSE(types.empty());
    const auto tierOf = [&](const std::string& file) {
        const auto found = lists.tiers.find(file);
        return found == lists.tiers.end() ? Tier::app : found->second;
    };
    static const std::regex include(R"(#include\s+"([\w/]+\.h)\")");
    static const std::regex word(R"(\b[A-Z]\w*\b)");
    for (const auto& [name, tier] : lists.tiers) {
        const auto found = files.find(name);
        if (found == files.end()) {
            ADD_FAILURE() << name << " is listed but not found under src";
            continue;
        }
        const std::string text = withoutComments(readFile(found->second));
        if (found->second.extension() == ".qml") {
            std::set<std::string> seen;
            for (std::sregex_iterator it(text.begin(), text.end(), word), end; it != end; ++it) {
                const auto type = types.find(it->str());
                if (type == types.end() || type->second == name || !seen.insert(type->first).second) continue;
                const Tier used = tierOf(type->second);
                EXPECT_TRUE(allowed(tier, used)) << name << " (" << tierName(tier) << ") uses " << type->first
                                                 << " from " << type->second << " (" << tierName(used) << ")";
            }
            continue;
        }
        for (std::sregex_iterator it(text.begin(), text.end(), include), end; it != end; ++it) {
            const fs::path header((*it)[1].str());
            const std::string first = header.begin()->string();
            const std::string file = header.filename().string();
            if (first == "core") {
                EXPECT_TRUE(tier != Tier::kit || kCoreHelpers.contains(file))
                    << name << " (kit) includes " << header.string() << ", which is not one of core's small helpers";
                continue;
            }
            if (file == fs::path(name).stem().string() + ".h" || file == fs::path(name).stem().string() + "_p.h") continue;
            if (!files.contains(file)) continue;  // generated, or another library's
            const Tier used = tierOf(file);
            EXPECT_TRUE(allowed(tier, used)) << name << " (" << tierName(tier) << ") includes " << header.string() << " ("
                                             << tierName(used) << ")";
        }
    }
}

// Why: the check above is only as good as its reading of the sources; a list naming nothing
// it can find, or no types found, would pass without checking anything. Input: a type the
// program surely has in each tier. Source of truth: the type map.
TEST(SourceTiers, TheCheckFindsTheProgramsTypes) {
    const auto types = qmlTypes(uiFiles());
    for (const char* type : {"Theme", "ThemePalette", "BrowseContext", "FolderTree", "Preferences", "Main"}) {
        EXPECT_TRUE(types.contains(type)) << type;
    }
    EXPECT_EQ(types.at("ThemePalette"), "theme_palette.h");
    EXPECT_EQ(types.at("Preferences"), "preferences.h");
}
