#pragma once
#include <string>

namespace perlin::ios {
    // The progress of a video export over the game. No text takes it away.
    void ShowExportProgress(const std::string& text, float fraction);
    bool TakeExportCancel();
    // Copies a video or picture into the photo library.
    bool PublishMedia(const std::string& path);
    void ShowPhotos();
}
