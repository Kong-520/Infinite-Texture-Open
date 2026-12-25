#include "core/Json.h"
#include "platform/auth/Session.h"
#include "platform/crypto/Crypto.h"
#include "platform/resource/Archive.h"
#include "platform/resource/OpenPackCipher.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>

using namespace infinite;
namespace fs = std::filesystem;

namespace {
int checks = 0;

void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}

template <typename Work>
void rejects(const std::string& code, Work work) {
    try { work(); }
    catch (const Error& error) {
        check(error.code == code, code + " received " + error.code);
        return;
    }
    throw std::runtime_error("Expected " + code);
}

std::string readFile(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read " + path.string());
    return {std::istreambuf_iterator<char>(input), {}};
}
}

int main(int argc, char** argv) {
    if (argc < 2) throw std::runtime_error("Missing fixtures directory");
    const fs::path fixtures(argv[1]);
    const Json manifest = parse(readFile(fixtures / "manifest.json"));

    auth::Session session;
    check(session.authorized(), "Open session is always authorized");
    check(session.authorized(auth::scriptCapability), "Open session allows local scripts");
    check(!session.authorized(1u), "Open session rejects unsupported capability bits");
    const auth::ResourceGrant grant = session.resources();
    check(grant.key.size() == 32, "Open built-in AES-128 key is 32 hex chars");

    check(resource::OpenPackCipher::matchesHeader("ITOPEN01extra"), "Open cipher magic accepted");
    check(!resource::OpenPackCipher::matchesHeader("ITOPEN0"), "Truncated open magic rejected");
    check(!resource::OpenPackCipher::matchesHeader("UNKNOWN1"), "Foreign header rejected");

    const resource::OpenPackCipher builtinCipher(grant.key);
    for (const cJSON* row = cJSON_GetObjectItemCaseSensitive(manifest.get(), "files")->child; row; row = row->next) {
        const std::string name = stringField(row, "name");
        const std::string expectedSha = stringField(row, "sha256");
        std::ifstream input(fixtures / name, std::ios::binary);
        std::ostringstream output(std::ios::binary);
        builtinCipher.decryptStream(input, output);
        check(crypto::hex(crypto::sha256(output.str())) == expectedSha, "Decoded hash matches for " + name);
    }

    const fs::path decodedArchive = fixtures / "decoded-archive.zip";
    resource::decodeArchive(fixtures / "pack-encrypted.bin", decodedArchive, grant.key, [] {});
    check(crypto::hex(crypto::sha256(readFile(decodedArchive))) == stringField(manifest.get(), "archiveSha256"),
        "Open decodeArchive round-trips ITOPEN01 encrypted archive");

    const resource::OpenPackCipher wrongKey(std::string(32, 'a'));
    for (const char* invalid : {
             "tampered-padding.bin", "truncated.bin", "trailing.bin", "bad-header.bin", "truncated-header.bin", "empty-body.bin"}) {
        rejects("resource_cipher", [&] {
            std::ifstream input(fixtures / invalid, std::ios::binary);
            std::ostringstream output(std::ios::binary);
            builtinCipher.decryptStream(input, output);
        });
    }
    rejects("resource_cipher", [&] {
        std::ifstream input(fixtures / "case-65537.bin", std::ios::binary);
        std::ostringstream output(std::ios::binary);
        wrongKey.decryptStream(input, output);
    });
    rejects("resource_key", [] { resource::OpenPackCipher badLen("1234"); });
    rejects("resource_key", [] { resource::OpenPackCipher badHex(std::string(32, 'z')); });

    std::cout << "PASS " << checks << " open-edition cipher and session checks\n";
}
