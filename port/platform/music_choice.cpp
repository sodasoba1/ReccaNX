#include "platform/music_choice.hpp"

#include "audio/more_formats.hpp"
#include "audio/mp3.hpp"
#include "audio/nsf.hpp"
#include "platform/music_library.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace recca::platform {
namespace {

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::vector<std::uint8_t> data;
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return data;
    }
    std::uint8_t buffer[4096];
    std::size_t size = 0;
    while ((size = std::fread(buffer, 1, sizeof(buffer), file)) > 0u) {
        data.insert(data.end(), buffer, buffer + size);
    }
    std::fclose(file);
    return data;
}

} // namespace

std::string choice_title(const MusicChoice& choice) {
    return choice.file.empty() ? "ORIGINAL"
        : choice.is_favorites() ? "ANY FAVORITE"
        : choice.file == kWholeFolder ? "ANY FILE"
        : choice.is_folder() ? "FOLDER " + choice.file.substr(0, choice.file.size() - 1u)
        : music_title(choice.file);
}

std::unique_ptr<recca::MusicStream> open_music(const std::string& path, int song, bool loop,
                                               SongNumber& number) {
    number = {};
    switch (music_kind(path)) {
    case MusicKind::kMp3: return recca::open_mp3(path, loop);
    case MusicKind::kVorbis: return recca::open_vorbis(path, loop);
    case MusicKind::kFlac: return recca::open_flac(path, loop);
    case MusicKind::kModule: return recca::open_module(path, loop);
    default: break;
    }
    const std::vector<std::uint8_t> file = read_file(path);
    recca::NsfHeader header;
    if (!recca::NsfHeader::parse(file.data(), file.size(), header)) {
        return nullptr;
    }
    number.songs = header.songs;
    number.song = song == 0 ? header.first_song
        : song < 0 ? 1 + -(song + 1) % header.songs : std::min(song, header.songs);
    return recca::NsfPlayer::create(file, number.song);
}

} // namespace recca::platform
