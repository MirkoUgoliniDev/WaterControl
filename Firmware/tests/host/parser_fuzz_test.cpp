#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
#include <memory>
#include <string>
#include "../../components/ota_update/manifest.hpp"
#include "../../components/provisioning/multipart_header.hpp"

int main()
{
    const std::string seed = R"({"version":"1.2.3","url":"https://example.test/fw.bin"})";
    std::mt19937 random(0x57415445);
    for (unsigned iteration = 0; iteration < 100000; ++iteration) {
        std::string input = seed;
        switch (iteration % 4) {
            case 0: input.resize(random() % (seed.size() + 1)); break;
            case 1:
                for (unsigned i = 0, n = random() % 12 + 1; i < n; ++i)
                    input[random() % input.size()] = static_cast<char>(random());
                break;
            case 2: input.insert(random() % input.size(), random() % 600, static_cast<char>(random())); break;
            case 3: input = std::string(random() % 1024, '\0');
                for (char& c : input) c = static_cast<char>(random());
                break;
        }
        // Exact-sized input allocation lets AddressSanitizer catch overreads
        // after truncated quotes, escapes, unicode sequences and delimiters.
        auto bytes = std::make_unique<char[]>(input.size() + 1);
        std::memcpy(bytes.get(), input.c_str(), input.size() + 1);
        char version[32] = {}, url[160] = {};
        const bool accepted = watercontrol::manifest::parse(bytes.get(), version, sizeof(version), url, sizeof(url));
        if (accepted) {
            assert(std::memchr(version, 0, sizeof(version)) && version[0]);
            assert(std::memchr(url, 0, sizeof(url)) && url[0]);
            assert(std::strncmp(url, "https://", 8) == 0 || std::strncmp(url, "http://", 7) == 0);
        }
    }
    for (unsigned padding = 0; padding <= 3073; ++padding) {
        watercontrol::MultipartHeader parser;
        auto result = watercontrol::MultipartHeader::Result::More;
        for (unsigned i = 0; i < padding; ++i) result = parser.consume('x');
        for (const char c : std::string("\r\n\r\n")) result = parser.consume(c);
        assert(result == (padding <= 3068 ? watercontrol::MultipartHeader::Result::Complete
                                         : watercontrol::MultipartHeader::Result::TooLong));
    }
    std::puts("Parser mutation tests passed (100000 inputs)");
}
