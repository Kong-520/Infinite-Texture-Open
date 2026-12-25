#include "formats/Infinity.h"
#include "core/Json.h"
#include <cassert>
#include <fstream>
#include <iterator>

int main(int argc, char** argv) {
    using namespace infinite;
    assert(argc == 4);
    std::ifstream input(argv[2], std::ios::binary);
    assert(input);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    try {
        const formats::IBuild document = formats::readInfinity(bytes);
        assert(std::string_view(argv[1]) == "valid");
        const std::vector<uint8_t> encrypted = formats::writeInfinity(document);
        assert(formats::readInfinity(encrypted) == document);
        const std::vector<uint8_t> plain = formats::writeIBuild(document);
        std::ofstream output(argv[3], std::ios::binary);
        output.write(reinterpret_cast<const char*>(encrypted.data()), encrypted.size());
        assert(output);
        std::ofstream canonical(std::string(argv[3]) + ".plain", std::ios::binary);
        canonical.write(reinterpret_cast<const char*>(plain.data()), plain.size());
        assert(canonical);
    } catch (const Error& error) {
        assert(std::string_view(argv[1]) == "invalid");
        assert(error.code == "infinity_file" || error.code == "invalid_ciphertext" || error.code == "ibuild_file");
    }
}
