#include "platform/music_library.hpp"

#include "audio/nsf.hpp"
#include "platform/rom_data.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <utility>

namespace recca::platform {
namespace {

constexpr std::size_t kDeepest = 12u; // folders in folders, in case a link leads back

unsigned char fold(char c) {
    return static_cast<unsigned char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
}

bool ends_with(const std::string& text, const char* suffix, std::size_t size) {
    return text.size() > size && compare_text(text.substr(text.size() - size), suffix) == 0;
}

bool is_music(const std::string& name) {
    return ends_with(name, ".nsf", 4u) || ends_with(name, ".mp3", 4u);
}

// Folder by folder: compares the first names in both paths, then the next ones.
bool path_before(const std::string& left, const std::string& right) {
    std::size_t at_left = 0;
    std::size_t at_right = 0;
    for (;;) {
        const std::size_t end_left = std::min(left.find('/', at_left), left.size());
        const std::size_t end_right = std::min(right.find('/', at_right), right.size());
        const std::string a = left.substr(at_left, end_left - at_left);
        const std::string b = right.substr(at_right, end_right - at_right);
        if (const int order = compare_text(a, b); order != 0) {
            return order < 0;
        }
        if (a != b) {
            return a < b;
        }
        if (end_left == left.size() || end_right == right.size()) {
            return end_right != right.size();
        }
        at_left = end_left + 1u;
        at_right = end_right + 1u;
    }
}

} // namespace

int compare_text(const std::string& left, const std::string& right) {
    const std::size_t shared = std::min(left.size(), right.size());
    for (std::size_t i = 0; i < shared; ++i) {
        if (fold(left[i]) != fold(right[i])) {
            return fold(left[i]) < fold(right[i]) ? -1 : 1;
        }
    }
    return left.size() == right.size() ? 0 : left.size() < right.size() ? -1 : 1;
}

bool contains_text(const std::string& text, const std::string& part) {
    return std::search(text.begin(), text.end(), part.begin(), part.end(),
                       [](char a, char b) { return fold(a) == fold(b); }) != text.end()
        || part.empty();
}

std::string music_title(const std::string& file) {
    const std::size_t slash = file.rfind('/');
    const std::size_t start = slash == std::string::npos ? 0u : slash + 1u;
    const std::size_t dot = file.rfind('.');
    return file.substr(start, dot == std::string::npos || dot < start ? std::string::npos
                                                                      : dot - start);
}

bool is_mp3(const std::string& file) {
    return ends_with(file, ".mp3", 4u);
}

MusicLibrary::MusicLibrary(std::string where, std::vector<std::string> names)
    : directory(std::move(where)), files(std::move(names)) {
    std::sort(files.begin(), files.end(), path_before);
    std::vector<std::string> titles;
    titles.reserve(files.size());
    by_title.reserve(files.size());
    for (const std::string& file : files) {
        by_title.push_back(static_cast<std::uint32_t>(titles.size()));
        titles.push_back(music_title(file));
    }
    std::sort(by_title.begin(), by_title.end(), [&](std::uint32_t left, std::uint32_t right) {
        const int order = compare_text(titles[left], titles[right]);
        return order != 0 ? order < 0 : left < right;
    });
}

int MusicLibrary::find(const std::string& file) const {
    const auto found = std::lower_bound(files.begin(), files.end(), file, path_before);
    return found == files.end() || *found != file ? -1 : static_cast<int>(found - files.begin());
}

MusicFile MusicLibrary::read(const std::string& file) const {
    MusicFile result{file, 1, 1};
    std::FILE* const stream =
        is_mp3(file) ? nullptr : std::fopen(join_path(directory, file).c_str(), "rb");
    if (stream == nullptr) {
        return result;
    }
    std::uint8_t data[recca::NsfHeader::kSize + 1u]; // a file has to go on after it
    const std::size_t size = std::fread(data, 1, sizeof(data), stream);
    std::fclose(stream);
    recca::NsfHeader header;
    if (recca::NsfHeader::parse(data, size, header)) {
        result.songs = header.songs;
        result.first_song = header.first_song;
    }
    return result;
}

MusicScanner::MusicScanner(std::string directory, std::function<void()> on_thread_start)
    : thread_([this, where = std::move(directory), start = std::move(on_thread_start)] {
          if (start) {
              start();
          }
          run(where);
      }) {}

MusicScanner::~MusicScanner() {
    stop_ = true;
    thread_.join();
}

void MusicScanner::run(const std::string& directory) {
    struct Folder {
        std::string name; // empty, or with / at its end
        std::size_t depth;
    };
    std::vector<Folder> folders{{"", 0u}};
    std::vector<std::string> files;
    while (!folders.empty() && !stop_) {
        const Folder folder = std::move(folders.back());
        folders.pop_back();
        std::error_code code;
        std::filesystem::directory_iterator item(join_path(directory, folder.name), code);
        for (const std::filesystem::directory_iterator end; !code && item != end && !stop_;
             item.increment(code)) {
            const std::string name = item->path().filename().string();
            if (name.empty() || name[0] == '.') {
                continue;
            }
            // Only the others are asked what they are: that can take a look at the card.
            if (is_music(name)) {
                files.push_back(folder.name + name);
                found_ = files.size();
                continue;
            }
            std::error_code status;
            if (folder.depth < kDeepest && item->is_directory(status) && !status) {
                folders.push_back({folder.name + name + "/", folder.depth + 1u});
            }
        }
    }
    if (!stop_) {
        result_ = std::make_shared<const MusicLibrary>(directory, std::move(files));
        done_ = true;
    }
}

} // namespace recca::platform
