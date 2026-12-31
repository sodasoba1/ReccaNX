#ifndef RECCA_PLATFORM_MUSIC_LIBRARY_HPP
#define RECCA_PLATFORM_MUSIC_LIBRARY_HPP

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace recca::platform {

struct MusicFile {
    std::string name; // its path in the music folder, with /
    int songs = 1;
    int first_song = 1;
};

// The names of the music files in a folder and all folders inside it.  It can hold tens
// of thousands, so nothing is opened to make it, and all who need it share one.
struct MusicLibrary {
    std::string directory;
    // Folder by folder: what a folder holds stands together.
    std::vector<std::string> files;
    // Numbers of files, by title from A to Z.
    std::vector<std::uint32_t> by_title;

    MusicLibrary(std::string where, std::vector<std::string> names);

    // Its number in files, or -1.
    int find(const std::string& file) const;
    // Opens a file to see how many songs it has.
    MusicFile read(const std::string& file) const;
};
using MusicFiles = std::shared_ptr<const MusicLibrary>;

// The name without folders and suffix.
std::string music_title(const std::string& file);
// By the end of the name.
enum class MusicKind {
    kNone,   // not music, or this build cannot play it
    kNsf,    // sound chips, without an end
    kMp3, kVorbis, kFlac,
    kModule, // of a tracker, with an end
};
MusicKind music_kind(const std::string& file);
// Whether text has part in it; capitals do not matter.
bool contains_text(const std::string& text, const std::string& part);
// -1, 0 or 1, without a difference between capitals and small letters.
int compare_text(const std::string& left, const std::string& right);

// Looks for the music on a thread of its own.
class MusicScanner {
public:
    MusicScanner(std::string directory, std::function<void()> on_thread_start);
    ~MusicScanner(); // gives up if it is not done
    MusicScanner(const MusicScanner&) = delete;
    MusicScanner& operator=(const MusicScanner&) = delete;

    std::size_t found() const { return found_; } // so far
    // The library once it is complete, until then nullptr.
    MusicFiles result() const { return done_ ? result_ : nullptr; }

private:
    std::atomic<std::size_t> found_{0};
    std::atomic<bool> stop_{false};
    std::atomic<bool> done_{false};
    MusicFiles result_;
    std::thread thread_; // last, because it uses the others

    void run(const std::string& directory);
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_MUSIC_LIBRARY_HPP
