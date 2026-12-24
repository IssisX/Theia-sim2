#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "check.h"
#include "core/log.h"

namespace {

std::vector<std::string> linesOf(const std::filesystem::path& file) {
    std::vector<std::string> lines;
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    return lines;
}

}  // namespace

TEST("log/its file never grows large and always holds the latest lines") {
    const auto folder = std::filesystem::temp_directory_path() / "theia_log";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const auto file = folder / "notes.txt", older = folder / "notes.txt.old";
    theia::keepLog(file, 1000);
    for (int i = 0; i < 100; ++i) THEIA_LOGI("line %d", i);
    THEIA_LOGE("%s", std::string(5000, '%').c_str());  // too long: cut, and not taken for a format
    THEIA_LOGI("the last");
    theia::keepLog("");
    THEIA_LOGI("only on the screen");

    std::vector<std::string> lines = linesOf(older);
    CHECK_LT(std::filesystem::file_size(older), 2100);
    CHECK_LT(1000, std::filesystem::file_size(older));
    for (const std::string& line : linesOf(file)) lines.push_back(line);
    CHECK(lines.back().ends_with(" the last"));
    CHECK(lines.end()[-2].find(" ! %%%") == 14);  // after date and time
    // No line in between is missing.
    const size_t n = lines.size() - 2;
    CHECK_LT(10, n);
    for (size_t i = 0; i < n; ++i) CHECK(lines[i].ends_with("line " + std::to_string(100 - n + i)));
    std::filesystem::remove_all(folder);
}
