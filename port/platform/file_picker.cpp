#include "platform/file_picker.hpp"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

namespace recca::platform {
namespace {

std::string lower_ascii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

bool has_extension(const std::string& name, const std::string& extension) {
    const std::size_t dot = name.find_last_of('.');
    return dot != std::string::npos && lower_ascii(name.substr(dot)) == extension;
}

} // namespace

bool list_directory(const std::string& directory, const std::string& extension,
                    std::vector<BrowserEntry>& entries, std::string* error) {
    entries.clear();
    std::error_code code;
    std::filesystem::directory_iterator iterator(directory, code);
    if (code) {
        if (error != nullptr) {
            *error = "cannot open " + directory + ": " + code.message();
        }
        return false;
    }
    for (const std::filesystem::directory_iterator end; iterator != end;
         iterator.increment(code)) {
        if (code) {
            if (error != nullptr) {
                *error = "cannot read " + directory + ": " + code.message();
            }
            entries.clear();
            return false;
        }
        const std::filesystem::directory_entry& item = *iterator;
        const std::string name = item.path().filename().string();
        if (name.empty() || name[0] == '.') {
            continue;
        }
        std::error_code status_code;
        const bool is_directory = item.is_directory(status_code);
        if (status_code) {
            continue;
        }
        if (is_directory) {
            entries.push_back(BrowserEntry{name, true});
        } else if (item.is_regular_file(status_code) && has_extension(name, extension)) {
            entries.push_back(BrowserEntry{name, false});
        }
    }
    std::sort(entries.begin(), entries.end(),
              [](const BrowserEntry& left, const BrowserEntry& right) {
                  if (left.directory != right.directory) {
                      return left.directory;
                  }
                  const std::string left_key = lower_ascii(left.name);
                  const std::string right_key = lower_ascii(right.name);
                  if (left_key != right_key) {
                      return left_key < right_key;
                  }
                  return left.name < right.name;
              });
    return true;
}

RomBrowser::RomBrowser(const std::string& start_directory) {
    std::string message;
    if (!open(start_directory, &message)) {
        // Fall back to the current directory when the start path is missing.
        std::error_code code;
        const std::filesystem::path current = std::filesystem::current_path(code);
        if (!code && open(current.string(), &message)) {
            return;
        }
        directory_ = start_directory;
        error_ = message;
    }
}

bool RomBrowser::open(const std::string& directory, std::string* error) {
    std::vector<BrowserEntry> listed;
    std::string message;
    if (!list_directory(directory, ".nes", listed, &message)) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
    directory_ = directory;
    entries_ = std::move(listed);
    selected_ = 0;
    error_.clear();
    return true;
}

void RomBrowser::refresh() {
    std::vector<BrowserEntry> listed;
    std::string message;
    if (list_directory(directory_, ".nes", listed, &message)) {
        entries_ = std::move(listed);
        if (entries_.empty()) {
            selected_ = 0;
        } else if (selected_ >= entries_.size()) {
            selected_ = entries_.size() - 1u;
        }
    } else {
        error_ = message;
    }
}

void RomBrowser::move(int delta) {
    if (entries_.empty()) {
        return;
    }
    const auto count = static_cast<long long>(entries_.size());
    long long index = static_cast<long long>(selected_) + delta;
    index %= count;
    if (index < 0) {
        index += count;
    }
    selected_ = static_cast<std::size_t>(index);
}

bool RomBrowser::has_entries() const {
    return !entries_.empty();
}

std::size_t RomBrowser::size() const {
    return entries_.size();
}

std::size_t RomBrowser::selected_index() const {
    return selected_;
}

const BrowserEntry* RomBrowser::entry(std::size_t index) const {
    if (index >= entries_.size()) {
        return nullptr;
    }
    return &entries_[index];
}

const BrowserEntry* RomBrowser::selected() const {
    return entry(selected_);
}

const std::string& RomBrowser::directory() const {
    return directory_;
}

const std::string& RomBrowser::error() const {
    return error_;
}

bool RomBrowser::parent() {
    std::error_code code;
    // "sdmc:/switch/" and "sdmc:/switch" are the same folder.
    std::string trimmed = directory_;
    while (trimmed.size() > 1u && trimmed.back() == '/'
           && trimmed[trimmed.size() - 2u] != ':') {
        trimmed.pop_back();
    }
    const std::filesystem::path current(trimmed);
    std::filesystem::path up = current.parent_path();
    if (!up.empty() && up.string().back() == ':') {
        up += "/"; // Switch device root: "sdmc:" -> "sdmc:/"
    }
    if (up.empty() || up == current) {
        return false;
    }
    std::string message;
    if (!open(up.string(), &message)) {
        error_ = message;
        return false;
    }
    return true;
}

std::string RomBrowser::selected_path() const {
    const BrowserEntry* item = selected();
    if (item == nullptr) {
        return std::string();
    }
    std::filesystem::path path(directory_);
    path /= item->name;
    return path.string();
}

} // namespace recca::platform
