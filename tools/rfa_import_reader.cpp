// SPDX-License-Identifier: GPL-3.0-or-later
// Index the input once and stream requested members through the same decoder
// used by the game. No archive-supplied name is used as a filesystem path.
#include "rfa.hpp"
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) try {
    std::vector<bf::Archive> archives;
    for (int i = 1; i < argc; ++i) {
        auto& archive = archives.emplace_back(argv[i]);
        std::cout << archive.entries().size() << '\n';
        for (const auto& entry : archive.entries()) {
            if (entry.name.find_first_of("\r\n") != std::string::npos)
                throw std::runtime_error("Unexpected newline in RFA member name");
            std::cout << entry.name << '\n';
        }
    }
    std::cout.flush();
    size_t group, member;
    while (std::cin >> group >> member) {
        auto& archive = archives.at(group);
        const auto& entry = archive.entries().at(member);
        auto data = archive.read(entry);
        std::cout << data.size() << '\n';
        std::cout.write(reinterpret_cast<const char*>(data.data()), data.size());
        std::cout.flush();
        if (!std::cout) return 1;
    }
    return std::cin.eof() ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
