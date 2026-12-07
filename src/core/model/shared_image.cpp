#include "core/model/shared_image.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>

namespace iv {

namespace {

// Runs work until nobody wants the file. When that stops it and this caller has not been stopped,
// such as a save still reading the picture after its view left, the caller goes on alone.
template <typename Work>
auto runShared(const std::stop_token& unwanted, const std::stop_token& stop, const Work& work) {
    if (!unwanted.stop_requested() && !stop.stop_requested()) {
        auto result = work(unwanted);
        if (result || !unwanted.stop_requested() || stop.stop_requested()) {
            return result;
        }
    }
    return work(stop);
}

class SharedSource final : public ImageSource {
public:
    SharedSource(std::shared_ptr<ImageSource> base, std::stop_token unwanted)
        : m_base(std::move(base)), m_unwanted(std::move(unwanted)), m_generated(m_base->subimages().size()) {}

    std::span<const SubimageInfo> subimages() const override { return m_base->subimages(); }

    Result<ImageBuffer> readTile(const TileCoord& coord, std::stop_token stop) override {
        auto tile = runShared(m_unwanted, stop, [&](const std::stop_token& token) { return m_base->readTile(coord, token); });
        if (tile && m_base->subimages()[static_cast<std::size_t>(coord.subimage)].levels[static_cast<std::size_t>(coord.level)].generated) {
            m_generated[static_cast<std::size_t>(coord.subimage)] = true;
        }
        return tile;
    }

    Result<ImageBuffer> roughLevel(int subimage, Size size, const std::stop_token& stop) override {
        if (m_generated[static_cast<std::size_t>(subimage)]) {
            return std::unexpected("the level itself is ready");
        }
        return runShared(m_unwanted, stop, [&](const std::stop_token& token) { return m_base->roughLevel(subimage, size, token); });
    }

private:
    std::shared_ptr<ImageSource> m_base;
    std::stop_token m_unwanted;
    std::vector<std::atomic<bool>> m_generated;  // by subimage: its generated levels are made
};

// What tells one state of a file from another.
struct FileStamp {
    std::filesystem::file_time_type modified;
    std::uintmax_t size = 0;
    bool operator==(const FileStamp&) const = default;
};

std::optional<FileStamp> stampOf(const std::filesystem::path& path) {
    std::error_code error;
    const auto modified = std::filesystem::last_write_time(path, error);
    if (error) {
        return std::nullopt;
    }
    const auto size = std::filesystem::file_size(path, error);
    return error ? std::nullopt : std::optional(FileStamp{modified, size});
}

}  // namespace

struct SharedImage::State {
    explicit State(std::filesystem::path file) : path(std::move(file)) {}

    const std::filesystem::path path;
    std::stop_source unwanted;
    std::mutex mutex;  // held while opening, so that a second view waits for the first
    std::optional<FileStamp> stamp;
    std::shared_ptr<ImageSource> source;

    Result<std::shared_ptr<ImageSource>> open(const std::stop_token& stop) {
        const std::scoped_lock lock(mutex);
        // Taken before reading: a file changed meanwhile then looks changed the next time.
        const std::optional<FileStamp> now = stampOf(path);
        if (source && now && now == stamp) {
            return source;
        }
        source.reset();
        auto opened = runShared(unwanted.get_token(), stop, [&](const std::stop_token& token) {
            return openImageSource(path, ReadPriority::Foreground, token);
        });
        if (opened) {
            source = std::make_shared<SharedSource>(std::move(*opened), unwanted.get_token());
            stamp = now;
            return source;
        }
        return opened;
    }
};

namespace {

struct Registry {
    std::mutex mutex;
    std::map<std::filesystem::path, std::weak_ptr<SharedImage>> images;
};

Registry& registry() {
    static Registry instance;
    return instance;
}

}  // namespace

std::shared_ptr<SharedImage> SharedImage::want(const std::filesystem::path& path) {
    Registry& all = registry();
    const std::scoped_lock lock(all.mutex);
    std::erase_if(all.images, [](const auto& entry) { return entry.second.expired(); });
    std::weak_ptr<SharedImage>& known = all.images[path];
    std::shared_ptr<SharedImage> image = known.lock();
    if (!image) {
        image.reset(new SharedImage(std::make_shared<State>(path)));
        known = image;
    }
    return image;
}

void SharedImage::interruptAll() {
    std::vector<std::shared_ptr<SharedImage>> alive;  // let go of after the lock
    Registry& all = registry();
    const std::scoped_lock lock(all.mutex);
    for (const auto& [path, known] : all.images) {
        if (auto image = known.lock()) {
            image->m_state->unwanted.request_stop();
            alive.push_back(std::move(image));
        }
    }
}

SharedImage::SharedImage(std::shared_ptr<State> state) : m_state(std::move(state)) {}

SharedImage::~SharedImage() { m_state->unwanted.request_stop(); }

SharedImage::Opener SharedImage::opener() const {
    return [state = m_state](const std::stop_token& stop) { return state->open(stop); };
}

}  // namespace iv
