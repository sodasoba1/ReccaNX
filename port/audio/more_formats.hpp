#ifndef RECCA_AUDIO_MORE_FORMATS_HPP
#define RECCA_AUDIO_MORE_FORMATS_HPP

#include "audio/music_stream.hpp"

#include <memory>
#include <string>

namespace recca {

// Formats that need a library.  A build without the libraries does not have them.
#ifdef RECCA_MORE_FORMATS
constexpr bool kMoreFormats = true;
#else
constexpr bool kMoreFormats = false;
#endif

// All return nullptr if the file cannot be played.
std::unique_ptr<MusicStream> open_vorbis(const std::string& path, bool loop);
std::unique_ptr<MusicStream> open_flac(const std::string& path, bool loop);
// Tracker music: IT, XM, S3M, MOD and relatives.
std::unique_ptr<MusicStream> open_module(const std::string& path, bool loop);

} // namespace recca

#endif // RECCA_AUDIO_MORE_FORMATS_HPP
