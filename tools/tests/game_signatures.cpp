#include "game/Signatures.cpp"
#include "game/ActorComponents.h"
#include <array>
#include <iostream>

using namespace infinite;
using namespace infinite::game;

namespace {
int checks = 0;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}

template<class Operation>
void rejects(Operation operation, const char* message) {
    try { operation(); }
    catch (const Error& error) {
        check(error.code == "game_signature", message);
        return;
    }
    throw std::runtime_error(message);
}

struct Fixture {
    alignas(4096) std::array<uint32_t, 4096> code{};
    alignas(4096) std::array<uintptr_t, 512> data{};
    Image image;

    Fixture() {
        image.segments = {{at(0), sizeof(code), PF_R | PF_X}, {dataAt(0), sizeof(data), PF_R | PF_W}};
        const char* owner = "12FixtureOwner";
        std::memcpy(data.data() + 8, owner, std::strlen(owner) + 1);
        data[17] = dataAt(8);
        data[33] = dataAt(16);
        data[34] = at(64);
        data[35] = at(64);
        data[36] = at(64);
    }

    uintptr_t at(size_t word) const { return reinterpret_cast<uintptr_t>(code.data() + word); }
    uintptr_t dataAt(size_t slot) const { return reinterpret_cast<uintptr_t>(data.data() + slot); }

    void reference(size_t word, uintptr_t target) {
        const auto delta = static_cast<int64_t>((target & ~uintptr_t{4095}) - (at(word) & ~uintptr_t{4095})) / 4096;
        const auto immediate = static_cast<uint32_t>(delta) & 0x1fffffU;
        code[word] = 0x90000000U | ((immediate & 3U) << 29) | ((immediate >> 2) << 5);
        code[word + 1] = 0x91000000U | ((target & 4095) << 10);
    }

    void branch(size_t word, uintptr_t target) {
        code[word] = 0x94000000U | (static_cast<uint32_t>((target - at(word)) / 4) & 0x03ffffffU);
    }
};

constexpr Word marker[] = {{0xd503201fU, UINT32_MAX}};
constexpr Word returning[] = {{0xd65f03c0U, UINT32_MAX}};
constexpr Word caller[] = {{0xa9bf7bfdU, UINT32_MAX}, {0x94000000U, 0xfc000000U}};
constexpr Word reference[] = {{0x90000000U, 0x9f00001fU}, {0x91000000U, 0xffc003ffU}};

void componentMembership() {
    std::array<unsigned char, 32> actor{};
    std::array<unsigned char, 88> registry{};
    std::array<unsigned char, 64> records{};
    std::array<unsigned char, 24> storage{};
    std::array<size_t, 4> buckets{SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX};
    std::array<const uint32_t*, 2> pages{};
    std::array<uint32_t, 2048> entries{};
    const auto put = [](auto& target, size_t offset, const auto& value) {
        std::memcpy(target.data() + offset, &value, sizeof(value));
    };
    constexpr auto hash = abi::ActorComponent_mobEffectsHash;
    check(!hasActorComponent(actor.data(), hash), "Absent actor registry");
    put(actor, abi::Actor_registryOffset, registry.data());
    put(registry, abi::ActorRegistry_bucketsOffset, buckets.data());
    put(registry, abi::ActorRegistry_bucketsEndOffset, buckets.data());
    check(!hasActorComponent(actor.data(), hash), "Empty component table");
    put(registry, abi::ActorRegistry_bucketsEndOffset, buckets.data() + buckets.size());
    put(registry, abi::ActorRegistry_recordsOffset, records.data());
    check(!hasActorComponent(actor.data(), hash), "Missing component hash");
    buckets[hash & 3] = 0;
    put(records, 0, size_t{1});
    put(records, abi::ActorRegistry_recordHashOffset, uint32_t{1});
    put(records, abi::ActorRegistry_recordBytes, SIZE_MAX);
    put(records, abi::ActorRegistry_recordBytes + abi::ActorRegistry_recordHashOffset, hash);
    check(!hasActorComponent(actor.data(), hash), "Hash collision with absent storage");
    put(records, abi::ActorRegistry_recordBytes + abi::ActorRegistry_recordStorageOffset, storage.data());
    put(storage, abi::ActorStorage_sparseOffset, pages.data());
    put(storage, abi::ActorStorage_sparseEndOffset, pages.data());
    check(!hasActorComponent(actor.data(), hash), "Empty sparse table");
    const uint32_t entity = 0x40000 | 2049;
    put(actor, abi::Actor_entityOffset, entity);
    put(storage, abi::ActorStorage_sparseEndOffset, pages.data() + 1);
    check(!hasActorComponent(actor.data(), hash), "Missing sparse page index");
    put(storage, abi::ActorStorage_sparseEndOffset, pages.data() + pages.size());
    check(!hasActorComponent(actor.data(), hash), "Unallocated sparse page");
    pages[1] = entries.data();
    entries[1] = 3;
    check(!hasActorComponent(actor.data(), hash), "Recycled entity version");
    entries[1] = 0x40003;
    check(hasActorComponent(actor.data(), hash), "Matching sparse component membership");
    entries[1] = UINT32_MAX;
    check(!hasActorComponent(actor.data(), hash), "Sparse tombstone");
}

void directAndBranch() {
    Fixture fixture;
    fixture.code[64] = marker[0].value;
    const Rule direct{.kind=Kind::Direct, .first={marker, 1}, .body={marker, 1}};
    check(resolveRule(fixture.image, direct) == fixture.at(64), "Direct selector");
    fixture.code[80] = marker[0].value;
    rejects([&] { resolveRule(fixture.image, direct); }, "Ambiguous selector remains ambiguous");
    fixture.code[80] = 0;

    fixture.code[8] = caller[0].value;
    fixture.branch(9, fixture.at(64));
    const Rule branch{.kind=Kind::Branch, .first={caller, 2}, .body={marker, 1}, .branchWord=1};
    check(resolveRule(fixture.image, branch) == fixture.at(64), "Forward BL");
    fixture.code[8] = 0;
    fixture.code[100] = caller[0].value;
    fixture.branch(101, fixture.at(64));
    check(resolveRule(fixture.image, branch) == fixture.at(64), "Backward BL");
    fixture.code[8] = caller[0].value;
    fixture.branch(9, fixture.at(64));
    rejects([&] { resolveRule(fixture.image, branch); }, "Two owners cannot collapse onto one callee");
    fixture.code[8] = 0;
    const Word independent[] = {{0xaa0003f3U, UINT32_MAX}, caller[1]};
    fixture.code[120] = independent[0].value;
    fixture.branch(121, fixture.at(64));
    const Rule paired{.kind=Kind::Branch, .first={caller, 2}, .body={marker, 1},
        .second={independent, 2}, .branchWord=1, .secondBranchWord=1};
    check(resolveRule(fixture.image, paired) == fixture.at(64), "Two independent callers agree on the entry");
    fixture.branch(121, fixture.at(80));
    rejects([&] { resolveRule(fixture.image, paired); }, "Second caller must name the same target");
    fixture.code[120] = 0;
    check(!resolveRule(fixture.image, paired), "Missing second caller rejects the entry");
}

void vtables() {
    Fixture fixture;
    fixture.code[64] = returning[0].value;
    fixture.code[90] = marker[0].value;
    const Rule table{.kind=Kind::Vtable, .owner="12FixtureOwner"};
    check(resolveRule(fixture.image, table) == fixture.dataAt(34), "RTTI address point");
    fixture.data[35] = fixture.dataAt(64);
    check(resolveRule(fixture.image, table) == 0, "Primary table requires three executable entries");
    fixture.data[35] = fixture.at(64) + 1;
    check(resolveRule(fixture.image, table) == 0, "Primary table entries are instruction aligned");
    fixture.data[35] = fixture.at(64);
    fixture.data[36] = 0;
    check(resolveRule(fixture.image, table) == 0, "Third primary entry is required");
    fixture.data[36] = fixture.at(64);
    Rule slot{.kind=Kind::VtableSlot, .body={returning, 1}, .second={marker, 1}, .owner="12FixtureOwner"};
    check(resolveRule(fixture.image, slot) == fixture.at(64), "Independent second selector requires no constructor reference");
    fixture.code[91] = marker[0].value;
    rejects([&] { resolveRule(fixture.image, slot); }, "Second selector whole-image uniqueness");
    fixture.code[91] = 0;
    slot.first = {marker, 1};
    rejects([&] { resolveRule(fixture.image, slot); }, "First selector agrees with vtable slot");
    slot.first = {returning, 1};
    check(resolveRule(fixture.image, slot) == fixture.at(64), "Matching slot witness");
    fixture.code[64] = 0;
    check(resolveRule(fixture.image, slot) == 0, "Changed slot body");
    fixture.data[41] = fixture.dataAt(16);
    fixture.data[42] = fixture.at(64);
    fixture.data[43] = fixture.at(64);
    fixture.data[44] = fixture.at(64);
    rejects([&] { resolveRule(fixture.image, table); }, "Multiple primary owner tables");
}

void ownedEntries() {
    Fixture fixture;
    fixture.code[10] = marker[0].value;
    std::array<Word, 320> body{};
    for (size_t i = 0; i < body.size(); ++i) {
        body[i] = {static_cast<uint32_t>(0x10000100U + i), UINT32_MAX};
        fixture.code[100 + i] = body[i].value;
    }
    const Rule owner{.kind=Kind::Direct, .first={marker, 1}};
    fixture.code[11] = 0x14000000U | (500 - 11);
    fixture.code[500] = returning[0].value;
    rejects([&] { fixture.image.branch(fixture.at(11)); }, "Tail branch cannot satisfy a linked call");
    fixture.branch(11, fixture.at(500));
    rejects([&] { fixture.image.branch(fixture.at(11), false); }, "Linked call cannot satisfy a tail branch");
    fixture.code[11] = 0x14000000U | (500 - 11);
    const Word ownedPattern[] = {marker[0], {0x14000000U, 0xfc000000U}};
    const Rule branch{.kind=Kind::OwnedBranch, .first={ownedPattern, 2}, .body={returning, 1},
        .branchWord=1, .dependency=&owner};
    check(resolveRule(fixture.image, branch) == fixture.at(500), "Owned branch follows verified owner");
    fixture.branch(11, fixture.at(500));
    const Word linkedPattern[] = {marker[0], {0x94000000U, 0xfc000000U}};
    const Rule callerIdentity{.kind=Kind::CallIdentity, .first={linkedPattern, 2}, .body={returning, 1}, .branchWord=1};
    const Rule linkedBranch{.kind=Kind::OwnedBranch, .first={linkedPattern, 2}, .body={returning, 1},
        .branchWord=1, .dependency=&callerIdentity};
    check(resolveRule(fixture.image, callerIdentity) == fixture.at(10), "Call identity returns verified caller");
    check(resolveRule(fixture.image, linkedBranch) == fixture.at(500), "Owned linked branch returns verified callee");
    fixture.code[30] = marker[0].value;
    fixture.branch(31, fixture.at(501));
    check(resolveRule(fixture.image, callerIdentity) == fixture.at(10), "Call identity selects the owner by its complete target body");
    fixture.code[501] = returning[0].value;
    rejects([&] { resolveRule(fixture.image, callerIdentity); }, "Two verified callers remain ambiguous");
    fixture.code[30] = fixture.code[31] = fixture.code[501] = 0;
    fixture.code[500] ^= 1;
    check(resolveRule(fixture.image, callerIdentity) == 0, "Call identity checks callee body");
    fixture.code[11] = 0x14000000U | (500 - 11);
    check(resolveRule(fixture.image, branch) == 0, "Owned branch checks complete target");
    const Rule window{.kind=Kind::DerivedWindow, .body={body.data(), body.size()},
        .dependency=&owner, .offset=90 * 4};
    check(resolveRule(fixture.image, window) == fixture.at(100), "Complete long derived window");
    fixture.code[419] ^= 1;
    check(resolveRule(fixture.image, window) == 0, "Last word of long body checked");

    fixture.reference(11, fixture.dataAt(64));
    fixture.code[500] = returning[0].value;
    fixture.code[510] = caller[0].value;
    fixture.data[64] = fixture.at(500);
    fixture.data[66] = fixture.at(510);
    const Rule closure{.kind=Kind::OwnedCallableEntry, .body={returning, 1}, .second={caller, 1},
        .slot=2, .dependency=&owner, .adrp={1, 0}, .consumer={2, 0}, .targetSize=24};
    check(resolveRule(fixture.image, closure) == fixture.at(510), "Owned closure invoke slot");
    fixture.data[64] = fixture.at(510);
    check(resolveRule(fixture.image, closure) == 0, "Closure copy member checked");
    fixture.data[64] = fixture.at(500);
    fixture.code[510] ^= 1;
    check(resolveRule(fixture.image, closure) == 0, "Closure invoke body checked");
}

void dataReferences() {
    Fixture fixture;
    fixture.reference(8, fixture.dataAt(100));
    fixture.code[10] = marker[0].value;
    fixture.reference(20, fixture.dataAt(100));
    fixture.code[22] = returning[0].value;
    const Word first[] = {reference[0], reference[1], marker[0]};
    const Word second[] = {reference[0], reference[1], returning[0]};
    const Rule rule{.kind=Kind::Data, .first={first, 3}, .second={second, 3}, .adrp={0, 0},
        .consumer={1, 1}, .targetSize=24, .alignment=8, .writable=true};
    check(resolveRule(fixture.image, rule) == fixture.dataAt(100), "Two data witnesses agree");
    fixture.reference(20, fixture.dataAt(101));
    rejects([&] { resolveRule(fixture.image, rule); }, "Conflicting data witnesses rejected");
    fixture.reference(20, fixture.dataAt(100));
    fixture.image.segments[1].flags = PF_R;
    check(resolveRule(fixture.image, rule) == 0, "Writable data contract");
    fixture.image.segments[1].flags = PF_R | PF_W;
    fixture.reference(8, fixture.dataAt(511));
    fixture.reference(20, fixture.dataAt(511));
    check(resolveRule(fixture.image, rule) == 0, "Complete data extent");
}

void classTableIdentity() {
    Fixture fixture;
    fixture.reference(8, fixture.dataAt(34));
    fixture.code[10] = marker[0].value;
    fixture.reference(20, fixture.dataAt(100));
    fixture.code[22] = marker[0].value;
    const Word constructor[] = {reference[0], reference[1], marker[0]};
    const Rule rule{.kind=Kind::ClassTableIdentity, .first={constructor, 3},
        .owner="12FixtureOwner", .adrp={0, 0}, .consumer={1, 0}};
    check(resolveRule(fixture.image, rule) == fixture.at(8), "Constructor selects its exact RTTI table");
    fixture.reference(20, fixture.dataAt(34));
    rejects([&] { resolveRule(fixture.image, rule); }, "Two constructors for one class remain ambiguous");
    fixture.reference(8, fixture.dataAt(100));
    check(resolveRule(fixture.image, rule) == fixture.at(20), "Unrelated constructor is excluded");
    fixture.reference(20, fixture.dataAt(100));
    check(resolveRule(fixture.image, rule) == 0, "Missing class reference rejects constructor");
}

void alternativesAndCache() {
    Fixture fixture;
    fixture.code[64] = marker[0].value;
    fixture.code[65] = returning[0].value;
    const Rule alternate{.kind=Kind::Direct, .first={returning, 1, -4}};
    const Rule* variants[] = {&alternate};
    const Rule rule{.kind=Kind::Direct, .first={marker, 1}, .alternatives=variants, .alternativeCount=1};
    check(resolveRule(fixture.image, rule) == fixture.at(64), "Reviewed variants agree");
    ResolutionCache cache;
    check(resolveRule(fixture.image, rule, &cache) == fixture.at(64), "Cached variants agree");
    check(resolveRule(fixture.image, rule, &cache) == fixture.at(64) && cache.patterns.size() == 2,
        "Repeated patterns reuse pre-hook scans");
    fixture.code[65] = 0;
    fixture.code[90] = returning[0].value;
    rejects([&] { resolveRule(fixture.image, rule); }, "Reviewed variants conflict");
    fixture.code[91] = returning[0].value;
    rejects([&] { resolveRule(fixture.image, rule); }, "Ambiguous variant cannot be ignored");

    const auto entry = std::find_if(std::begin(catalog), std::end(catalog), [](const auto& item) {
        return std::string_view(item.name) == "ResourceSource_StringInit";
    });
    const auto pattern = entry->rule->first;
    for (size_t i = 0; i < pattern.count; ++i) fixture.code[600 + i] = pattern.words[i].value;
    Signatures signatures(fixture.image);
    signatures.prepare();
    check(signatures.resolve("ResourceSource_StringInit") == fixture.at(600), "Generated production catalog");
    fixture.code[600] ^= UINT32_MAX;
    check(signatures.resolve("ResourceSource_StringInit") == fixture.at(600), "Resolved entry survives later hook patch");
    const auto absent = std::find_if(std::begin(catalog), std::end(catalog), [](const auto& item) {
        return std::string_view(item.name) == "ResourceSource_CompositeAppend";
    });
    const auto missing = absent->rule->first;
    for (size_t i = 0; i < missing.count; ++i) fixture.code[1000 + i] = missing.words[i].value;
    rejects([&] { signatures.resolve("ResourceSource_CompositeAppend"); }, "Pre-patch failure cannot become a later patch match");
    rejects([&] { signatures.resolve("Missing"); }, "Unknown logical key");
}

void namedDataReferences() {
    Fixture fixture;
    fixture.reference(8, fixture.dataAt(100));
    fixture.reference(10, fixture.dataAt(110));
    fixture.code[12] = marker[0].value;
    constexpr unsigned char name[] = "lit";
    std::memcpy(fixture.data.data() + 110, name, sizeof(name));
    const Word pattern[] = {reference[0], reference[1], reference[0], reference[1], marker[0]};
    const Rule rule{.kind=Kind::NamedData, .first={pattern, 5}, .adrp={0, 2}, .consumer={1, 3},
        .targetSize=24, .alignment=8, .writable=true, .targetBytes=name, .targetBytesCount=sizeof(name)};
    check(resolveRule(fixture.image, rule) == fixture.dataAt(100), "Named descriptor and name share one verified owner");
    reinterpret_cast<char*>(fixture.data.data() + 110)[2] = 'x';
    check(!resolveRule(fixture.image, rule), "Named descriptor checks complete name bytes");
    std::memcpy(fixture.data.data() + 110, name, sizeof(name));
    fixture.reference(10, fixture.at(4095) + 3);
    check(!resolveRule(fixture.image, rule), "Named descriptor checks name extent before reading");
    fixture.reference(10, fixture.dataAt(110));
    fixture.reference(8, fixture.dataAt(511));
    check(!resolveRule(fixture.image, rule), "Named descriptor checks full descriptor extent");
}

void scaledPageLoads() {
    Fixture fixture;
    const uintptr_t target = fixture.dataAt(27);
    for (uint32_t opcode : {0xb9400000U, 0xf9400000U, 0xfd400000U}) {
        fixture.reference(8, target);
        const uint32_t width = opcode == 0xb9400000U ? 4 : 8;
        const uint32_t immediate = static_cast<uint32_t>(target & 4095) / width;
        fixture.code[9] = opcode | (immediate << 10);
        check(fixture.image.pageAddress(fixture.at(8), fixture.at(9)) == target,
            "Scaled LDR W, X and D consumers preserve the byte address");
        fixture.code[9] |= 1U << 5;
        rejects([&] { fixture.image.pageAddress(fixture.at(8), fixture.at(9)); },
            "Scaled consumer must use its ADRP base register");
    }
    fixture.reference(8, target);
    fixture.code[9] = 0xb9000000U;
    rejects([&] { fixture.image.pageAddress(fixture.at(8), fixture.at(9)); },
        "Stores are not address load consumers");
}
}

int main() {
    componentMembership();
    directAndBranch();
    vtables();
    ownedEntries();
    dataReferences();
    classTableIdentity();
    namedDataReferences();
    scaledPageLoads();
    alternativesAndCache();
    std::cout << "PASS " << checks << " central ABI signature checks\n";
}
