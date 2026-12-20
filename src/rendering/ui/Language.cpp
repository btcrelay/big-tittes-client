#include "rendering/ui/Language.hpp"

#include "rendering/ui/Assets.hpp"
#include "rendering/ui/Preferences.hpp"

#include <array>
#include <map>
#include <string>

namespace bigtittes::rendering::ui::language {
namespace {

std::array<std::map<std::string, std::string, std::less<>>, preferences::language_codes.size()> tables;

}

void load() {
    for (const auto& file : assets::languages()) {
        std::size_t index = 0;
        while (index < preferences::language_codes.size() && preferences::language_codes[index] != file.name) {
            ++index;
        }
        if (index == preferences::language_codes.size()) {
            continue;
        }

        const std::string_view text(reinterpret_cast<const char*>(file.data.data()), file.data.size());
        std::size_t start = 0;
        while (start < text.size()) {
            std::size_t end = text.find('\n', start);
            if (end == std::string_view::npos) {
                end = text.size();
            }
            std::string_view line = text.substr(start, end - start);
            start = end + 1;
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }
            const std::size_t split = line.find('=');
            if (line.empty() || line.front() == '#' || split == std::string_view::npos) {
                continue;
            }
            tables[index].emplace(std::string(line.substr(0, split)), std::string(line.substr(split + 1)));
        }
    }
}

std::string_view tr(std::string_view english) {
    const int index = preferences::get().language;
    if (index <= 0) {
        return english;
    }
    const auto& table = tables[static_cast<std::size_t>(index)];
    const auto match = table.find(english);
    return match == table.end() ? english : std::string_view(match->second);
}

}
