#ifndef RECCA_PLATFORM_MUSIC_CHOICE_HPP
#define RECCA_PLATFORM_MUSIC_CHOICE_HPP

#include "audio/music_stream.hpp"

#include <memory>
#include <string>

namespace recca::platform {

// What plays in place of a game track: a file in the music folder, or one of many.
struct MusicChoice {
    // Empty = the original.  With / at the end any file in that folder and the folders
    // inside it; / alone is the whole music folder.  kFavoritesChoice = any favorite.
    std::string file;
    int song = 1;     // for files with more than one; 0 = the file's first song

    bool is_folder() const { return !file.empty() && file.back() == '/'; }
    bool is_favorites() const { return file == "*"; }
    bool is_one_file() const { return !file.empty() && !is_folder() && !is_favorites(); }

    bool operator==(const MusicChoice& other) const {
        return file == other.file && song == other.song;
    }
};

constexpr char kFavoritesChoice[] = "*";
constexpr char kWholeFolder[] = "/";
// For the menu.
std::string choice_title(const MusicChoice& choice);

// Which song of a file plays.
struct SongNumber {
    int song = 1;
    int songs = 1;
};

// nullptr when the file cannot be played.  song counts from 1, and 0 is the file's first
// song.  Below 0 it picks one: every number below 0 stands for one of them.
std::unique_ptr<recca::MusicStream> open_music(const std::string& path, int song, bool loop,
                                               SongNumber& number);

} // namespace recca::platform

#endif // RECCA_PLATFORM_MUSIC_CHOICE_HPP
