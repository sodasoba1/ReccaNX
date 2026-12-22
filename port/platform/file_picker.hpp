#ifndef RECCA_PLATFORM_FILE_PICKER_HPP
#define RECCA_PLATFORM_FILE_PICKER_HPP

#include <cstddef>
#include <string>
#include <vector>

namespace recca::platform {

struct BrowserEntry {
    std::string name;
    bool directory = false;
};

// List subdirectories and the files with an extension (".nes", in lower case;
// files match in any case).  Directories come first, then files, each sorted by name.
// Entries whose name starts with '.' are skipped.
bool list_directory(const std::string& directory, const std::string& extension,
                    std::vector<BrowserEntry>& entries, std::string* error = nullptr);

// Directory navigation model for the built-in ROM picker.  The SDL frontend
// only draws this model and forwards input to it.
class RomBrowser {
public:
    explicit RomBrowser(const std::string& start_directory);

    bool open(const std::string& directory, std::string* error = nullptr);
    void refresh();
    void move(int delta);
    bool has_entries() const;
    std::size_t size() const;
    std::size_t selected_index() const;
    const BrowserEntry* entry(std::size_t index) const;
    const BrowserEntry* selected() const;
    const std::string& directory() const;
    const std::string& error() const;
    bool parent();
    std::string selected_path() const;

private:
    std::string directory_;
    std::vector<BrowserEntry> entries_;
    std::size_t selected_ = 0;
    std::string error_;
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_FILE_PICKER_HPP
