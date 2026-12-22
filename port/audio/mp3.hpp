#ifndef RECCA_AUDIO_MP3_HPP
#define RECCA_AUDIO_MP3_HPP

#include "audio/music_stream.hpp"

#include <memory>
#include <string>

namespace recca {

// Plays an MP3 file, reading it bit by bit.  With loop it starts again without the
// silence that encoders add, if the file says how long that is (LAME does).
// Returns nullptr when the file has no MP3 audio.
std::unique_ptr<MusicStream> open_mp3(const std::string& path, bool loop);

} // namespace recca

#endif // RECCA_AUDIO_MP3_HPP
