#include "container.h"

#include <algorithm>

#include "mod_file.h"
#include "paths.h"

namespace rb2::modloader {

Container inspect_container(const std::filesystem::path& file) {
    ModFile stream(file);
    if (!stream) return {Platform::Auto, "asset could not be opened"};
    std::string start(size_t(std::min<uint64_t>(stream.size(), 0x10000)), '\0');  // the names of the parts inside are near the start
    if (!stream.read(start.data(), start.size(), 0)) return {Platform::Auto, "asset could not be opened"};
    start = lower(std::move(start));
    if (!start.starts_with("stpz") && !start.starts_with("stpk")) return {Platform::Auto, "unrecognized container magic"};

    const auto has = [&](const char* text) { return start.find(text) != std::string::npos; };
    const bool x360 = has("_x360.") || has("_x360_"), ps3 = has("_ps3.") || has("_ps3_");
    if (x360 && ps3) return {Platform::Auto, "both X360 and PS3 internal markers were found", true};
    if (x360) return {Platform::X360, "X360 internal component marker", true};
    if (ps3) return {Platform::Ps3, "PS3 internal component marker", true};
    if (has("sprp")) return {Platform::Ps3, "PS3 SPR magic", true};
    return {Platform::Auto, "container has no proven platform marker", true};
}

}  // namespace rb2::modloader
