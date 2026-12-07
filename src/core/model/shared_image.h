#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <stop_token>

#include "core/model/image_source.h"

namespace iv {

// One opened file for every view that shows it, so that going from the preview to the large view
// and back does not decode it again. A view holds what want() gives for as long as it shows
// the file, or is loading it; views that hold it at the same time get the same source.
//
// Decoding the views share is not stopped by the view that happened to start it, only once no
// view wants the file: one that takes over half way waits for the rest instead of starting
// again. For that the next view has to want the file before the last one lets go of it.
class SharedImage {
public:
    // Opens the file on a worker, or gives the source that is open already. The file is opened
    // again when its time or size changed, so a changed file is never shown stale.
    using Opener = std::function<Result<std::shared_ptr<ImageSource>>(const std::stop_token&)>;

    // Cheap, and does not touch the file. From any thread.
    static std::shared_ptr<SharedImage> want(const std::filesystem::path& path);

    // Stops all decoding that only goes on for the views sharing it. For a view about to wait for
    // its tasks, one of which may be decoding for another view. Whoever still wants the pixels
    // decodes them on its own, so this costs time and never a picture.
    static void interruptAll();

    ~SharedImage();
    SharedImage(const SharedImage&) = delete;
    SharedImage& operator=(const SharedImage&) = delete;

    // For a task to keep: unlike this object, it does not count as wanting the file.
    Opener opener() const;

private:
    struct State;
    explicit SharedImage(std::shared_ptr<State> state);
    std::shared_ptr<State> m_state;
};

}  // namespace iv
