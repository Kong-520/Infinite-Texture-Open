#include "script/Scripts.h"
#include "services/InventorySnapshot.h"
#include "services/ChunkGrid.h"
#include "services/Crafting.h"
#include "services/BlockQueries.h"
#include "platform/crypto/Crypto.h"
#include <atomic>
#include <cassert>
#include <future>
#include <iostream>
#include <unistd.h>

using namespace infinite;
using namespace infinite::script;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

static std::atomic<unsigned> screenActivations{0};
void infinite::script::activateScriptLabels() { ++screenActivations; }

bool operator==(const Value& value, std::string_view text) {
    return value.is_string() && text.compare(value.string()) == 0;
}
bool operator==(const Value& value, double number) {
    return value.is_number() && value.number() == number;
}

Playback infinite::script::openPlayback() {
    return [id = 0](const Value& command, std::string_view data) mutable -> Value {
        const std::string& name = argument(command, 0);
        if (name == "scriptMediaCreate") {
            if (data != "test") throw Error("fixture", "wrong media payload");
            ++id;
            return Value{{"name", command.at(1)}, {"duration", 500}, {"id", id}};
        }
        if (name == "scriptMediaPlay" && command.at(1) == 1 && command.at(2) == 1) return 9;
        if (name == "scriptMediaRelease" && command.at(1).integer() <= 2) return nullptr;
        if (command.at(1) != 9) throw Error("fixture", "wrong channel");
        if (name == "scriptMediaSetPosition" && command.at(2) == 123) return nullptr;
        if (name == "scriptMediaGetPosition") return 123;
        if (name == "scriptMediaSetVolume" && command.at(2) == 0.25) return nullptr;
        if (name == "scriptMediaGetVolume") return 0.25;
        if (name == "scriptMediaSetMute" && command.at(2) == 1) return nullptr;
        if (name == "scriptMediaGetMute" || name == "scriptMediaIsPlaying") return true;
        if (name == "scriptMediaSetPaused" && command.at(2) == 0) return nullptr;
        if (name == "scriptMediaGetPaused") return false;
        if (name == "scriptMediaStop") return nullptr;
        throw Error("fixture", "unexpected media request " + name);
    };
}

namespace {
unsigned checks = 0;
void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}
template<class F> void rejects(F action, const std::string& message) {
    bool rejected = false;
    try { action(); } catch (const std::exception&) { rejected = true; }
    check(rejected, message);
}
struct Directory {
    fs::path path = fs::temp_directory_path() / ("infinite-script-test-" + std::to_string(::getpid()));
    Directory() { fs::create_directory(path); }
    ~Directory() { fs::remove_all(path); }
};
std::string run(const fs::path& directory, const std::string& source, std::string& log) {
    Api api(directory, "test.js", [](const auto&, const auto&) -> Value { return nullptr; },
        [&](std::string line) { log = std::move(line); });
    Engine engine([&](const auto& args) { return api.call(args); }, [] { return true; });
    return engine.execute(source, "test.js");
}
Value row(Scripts& scripts, const std::string& name) {
    const auto state = Value::parse(encode(scripts.status().get()));
    const Value rows = state["scripts"];
    for (size_t index = 0; index < rows.size(); ++index) {
        const Value item = rows.at(index);
        if (item["name"] == name) return item;
    }
    throw std::runtime_error("missing script " + name);
}
Value finish(Scripts& scripts, const std::string& name) {
    const auto end = std::chrono::steady_clock::now() + 4s;
    for (;;) {
        const auto item = row(scripts, name);
        if (item["state"] != "running" && item["state"] != "stopping") return item;
        if (std::chrono::steady_clock::now() > end) throw std::runtime_error("script did not finish " + name);
        std::this_thread::sleep_for(5ms);
    }
}
}

int main(int argc, char** argv) {
    try {
        if (argc != 3) throw std::runtime_error("recipe and item name assets required");
        const Json catalog = parse(readFile(argv[1], 1024 * 1024));
        const Crafting crafting(*catalog);
        const Json definitions = parse(readFile(argv[2], 1024 * 1024));
        const Json files = parse("[]");
        const DisplayNames names(*definitions, *files);
        Directory temporary;
        const auto root = temporary.path;
        std::string log;
        auto execute = [&](const std::string& source) {
            const auto error = run(root, source, log);
            check(error.empty(), "script error " + error);
        };
        execute("console.log('中文', 3)");
        check(log == "中文 3", "console");
        execute("let id=setInterval(()=>{clearInterval(id); console.log('timer')},10)");
        check(log == "timer", "timer callback");
        execute("Promise.resolve().then(()=>console.log('promise'))");
        check(log == "promise", "promise jobs");
        check(!run(root, "Promise.reject(Error('rejection'))", log).empty(), "rejected promise");
        execute("for (const name of ['getRecentSounds','toggleSoundCompass','toggleBarrelRoll','toggleDynamicLight','toggleFreeCam','togglePlayerRender','toggleToolGlow','toggleDroppedItem3D','toggleFirstPersonItemAnimation','configureRenderScale','getRenderScale','configureRenderStyle','getRenderStyle','getClientVisualSettings','configureClientVisuals']) if (typeof JsBridge[name] !== 'function') throw Error(name); const spatial=require('spatialAudio'); if(typeof spatial.status !== 'function' || typeof spatial.toggle !== 'function' || typeof spatial.configure !== 'function' || Game.modules().length !== 23 || !Game.modules().includes('spatialAudio')) throw Error('spatialAudio module'); const building=require('building'); if(typeof building.resumeExecution !== 'function' || typeof building.undoExecution !== 'function') throw Error('building execution module')");
        execute("exit(); throw Error('after exit')");
        check(!run(root, "while(true){}", log).empty(), "execution timeout");

        std::atomic<bool> authorized{true};
        Engine loop([](const auto& args) -> Value { return args[0] == "$methods" ? Value::array() : Value{}; },
            [&] { return authorized.load(); });
        auto loopResult = std::async(std::launch::async, [&] { return loop.execute("while(true){}", "loop.js"); });
        std::this_thread::sleep_for(30ms);
        loop.stop();
        check(loopResult.wait_for(500ms) == std::future_status::ready, "stop loop");
        loopResult.get();
        Engine sleeper([](const auto& args) -> Value { return args[0] == "$methods" ? Value::array() : Value{}; },
            [&] { return authorized.load(); });
        auto sleepResult = std::async(std::launch::async, [&] { return sleeper.execute("__sleep(10000)", "sleep.js"); });
        std::this_thread::sleep_for(30ms);
        authorized.store(false);
        check(sleepResult.wait_for(500ms) == std::future_status::ready, "authorization stops sleep");
        sleepResult.get();

        execute(R"JS(const sp=require('sp'); sp.putString('nul\0key','值\0结尾'); sp.putLong('long',9223372036854775807n); console.log(sp.getString('nul\0key'));)JS");
        check(log == std::string("值\0结尾", 10), "NUL settings in VM");
        execute("console.log(require('sp').getString('nul\\0key'))");
        check(log == std::string("值\0结尾", 10), "NUL settings restart");
        const auto settings = Value::parse(readFile(root / ".settings/test.js.json", 65536));
        check(settings.at(std::string("nul\0key", 7))["value"] == std::string("值\0结尾", 10), "legacy settings schema");
        execute("const sp=require('sp'); console.log(String(sp.getLong('long')))");
        check(log == "9223372036854775807", "64 bit settings");
        execute(R"JS(const fs=require('fs'); fs.write('a','中\0文'); console.log(fs.read('a'));)JS");
        check(log == std::string("中\0文", 7), "NUL text file");
        execute("console.log(require('fs').fileSize('a'))");
        check(log == "7", "file size bigint");
        execute("const fs=require('fs'); fs.createDirectories('dir/sub'); fs.copy('a','dir/b'); console.log(fs.list('dir').length)");
        check(log == "2", "one level file listing");
        execute("const fs=require('fs'); fs.rename('dir','renamed'); console.log(fs.exists('renamed/sub'))");
        check(log == "true", "directory rename");
        execute("const fs=require('fs'); fs.copy('renamed','omitted',64); console.log(fs.exists('omitted'))");
        check(log == "false", "nonrecursive directories-only copy leaves target absent");
        execute("const fs=require('fs'); fs.write('replace','old'); fs.rename('a','replace'); console.log(fs.read('replace'))");
        check(log == std::string("中\0文", 7), "rename replaces existing file");
        execute("const fs=require('fs'); fs.write('a','timestamp'); fs.lastWriteTime('a',-1n); fs.copyFile('a','timed'); console.log(fs.lastWriteTime('timed'))");
        check(log == "-1", "copy publishes source timestamp");
        check(!run(root, "const fs=require('fs'); fs.currentPath('renamed/sub'); fs.removeAll('/script/renamed')", log).empty(),
            "remove rejects current directory ancestor");
        execute("const fs=require('fs'); fs.lastWriteTime('a',-1n); console.log(fs.lastWriteTime('a'))");
        check(log == "-1", "negative file timestamp");
        execute("const fs=require('fs'); console.log(fs.removeAll('missing/child'))");
        check(log == "0", "remove absent path");
        check(!run(root, "require('fs').read('../escape')", log).empty(), "path isolation");
        check(!run(root, "require('fs').write('large',new Uint8Array(49153))", log).empty(), "file quota");
        fs::create_symlink(root / ".settings/test.js.json", root / ".data/test.js/link");
        check(!run(root, "require('fs').read('link')", log).empty(), "symlink isolation");
        fs::remove(root / ".data/test.js/link");
        execute("const c=require('crypto'); console.log(Array.from(new Uint8Array(c.digest('sha-256',new Uint8Array([97,98,99])))).map(b=>b.toString(16).padStart(2,'0')).join(''))");
        check(log == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA256");
        execute("const c=require('crypto'); console.log(new Uint8Array(c.uncompress(c.compress('abc'))).length)");
        check(log == "3", "compression");
        execute("const c=require('crypto'), key=new Uint8Array(16),iv=new Uint8Array(16); const data=c.encrypt({cipher:'aes-128-cbc',key,iv,data:new Uint8Array([1,2,3])}); console.log(Array.from(new Uint8Array(c.decrypt({cipher:'aes-128-cbc',key,iv,data}))))");
        check(log == "[1,2,3]", "AES CBC");

        execute("const n=require('nbt'); console.log(Array.from(new Uint8Array(n.encode('{a:127b}'))))");
        check(log == "[10,0,0,1,1,0,97,127,0]", "named little-endian NBT bytes");
        execute(R"JS(
            const n = require('nbt');
            const source = '{b:-128b,s:32767s,i:-2147483648,l:9223372036854775807L,f:-0f,d:-0d,' +
                'str:"中\\\\文",ba:[B;-128b,127b],ia:[I;-2147483648,2147483647],la:[L;-9223372036854775808L],' +
                'list:[{a:true},{a:false}],empty:[],child:{"__proto__":1,"constructor":2},}';
            const buffer = n.encode(source);
            const typed = n.decode(buffer, 'typed');
            const object = n.decode(buffer, 'object');
            if (typed.name !== '' || typed.type !== 10 || typed.value.list.elementType !== 10 ||
                typed.value.empty.elementType !== 0 || object.l !== 9223372036854775807n ||
                !(object.ba instanceof Int8Array) || !(object.ia instanceof Int32Array) ||
                !(object.la instanceof BigInt64Array) || object.la[0] !== -9223372036854775808n ||
                Object.getPrototypeOf(object.child) !== null || object.child.__proto__ !== 1 ||
                !Object.is(object.f, -0) || !Object.is(object.d, -0) || object.str !== '中\\文') throw Error('NBT types');
            const a = new Uint8Array(buffer), b = new Uint8Array(n.encode(typed)), c = new Uint8Array(n.encode(n.decode(buffer)));
            if (String(a) !== String(b) || String(a) !== String(c)) throw Error('NBT roundtrip');
            console.log('nbt types');
        )JS");
        check(log == "nbt types", "NBT all tag types and roundtrips");
        execute(R"JS(
            const n = require('nbt');
            const source = {name:'根',type:10,value:{f:{type:5,value:NaN,nanBits:0xff812345},
                d:{type:6,value:NaN,nanBits:0xfff0123456789abcn},infinity:{type:6,value:Infinity}}};
            const buffer = n.encode(source), result = n.decode(buffer, 'typed');
            if (result.name !== '根' || result.value.f.nanBits !== source.value.f.nanBits ||
                result.value.d.nanBits !== source.value.d.nanBits || n.decode(buffer,'object').infinity !== Infinity ||
                String(new Uint8Array(n.encode(result))) !== String(new Uint8Array(buffer))) throw Error('NaN bits');
            console.log('nbt nan');
        )JS");
        check(log == "nbt nan", "NBT NaN payloads and nonfinite typed values");
        execute(R"JS(
            const n = require('nbt'), fs = require('fs');
            n.saveToFile('nbt', '{"message":"中",value:3L}');
            const bytes = new Uint8Array(fs.read('nbt','binary'));
            const padded = new Uint8Array(bytes.length + 4); padded.set(bytes, 2);
            if (n.decode(padded.subarray(2,-2),'object').value !== 3n || n.loadData('nbt','object').message !== '中') throw Error('NBT files');
            console.log(n.loadData('nbt'));
        )JS");
        check(log == "{\"message\":\"中\",\"value\":3L}", "NBT file and byte view compatibility");
        execute("const n=require('nbt'); const b=n.encode({name:'',type:10,value:{s:{type:8,value:'a'.repeat(49142)}}}); console.log(b.byteLength)");
        check(log == "49152", "NBT exact binary limit");
        const std::vector<std::string> invalidNbt{
            "n.encode('{x:128b}')", "n.encode('{x:32768s}')", "n.encode('{x:2147483648}')",
            "n.encode('{x:9223372036854775808L}')", "n.encode('{x:3.5e38f}')", "n.encode('{x:1e309d}')",
            "n.encode('{x:[1,2b]}')", "n.encode('{x:[B;1]}')", "n.encode('{x:[L;1]}')",
            "n.encode('{a:1,a:2}')", "n.encode('{\"__proto__\":1,\"__proto__\":2}')",
            R"JS(n.encode(String.raw`{a:"x\ny"}`))JS", "n.encode('{}{}')", "n.encode('[]')",
            "n.decode(new Uint8Array([10,0,0]))", "n.decode(new Uint8Array([10,0,0,0,0]))",
            "n.decode(new Uint8Array([10,0,0,8,1,0,97,1,0,255,0]))",
            "n.decode(new Uint8Array([10,0,0,9,1,0,97,0,1,0,0,0,0]))",
            "n.decode(new Uint8Array([10,0,0,7,1,0,97,255,255,255,255,0]))",
            "n.decode(n.encode('{}'),'unknown')",
            "n.encode({name:'',type:10,value:{a:{type:9,elementType:0,value:[{type:1,value:0}]}}})",
            "n.encode({name:'',type:10,value:{a:{type:5,value:NaN,nanBits:0x7f800000}}})",
            "n.encode({name:'',type:10,value:{a:{type:6,value:NaN,nanBits:0x7ff0000000000000n}}})",
            "n.encode({name:'',type:10,value:{a:{type:5,value:1,nanBits:0x7f800001}}})",
            "n.decode(n.encode({name:'',type:10,value:{a:{type:6,value:NaN}}}))",
            "n.encode({name:'',type:10,value:{s:{type:8,value:'a'.repeat(49143)}}})",
            "n.encode(' '.repeat(524289))",
            "n.encode('{a:'.repeat(33)+'0'+'}'.repeat(33))",
            "n.encode({name:'',type:10,value:Object.fromEntries(Array.from({length:4096},(_,i)=>['k'+i,{type:1,value:0}]))})",
            "n.saveToFile('nbt', {name:'',type:10,value:{}})"
        };
        for (const auto& source : invalidNbt) {
            check(!run(root, "const n=require('nbt');" + source, log).empty(), "invalid NBT accepted " + source);
        }
        execute("const fs=require('fs'); console.log(JSON.stringify(fs.status('a/child')))");
        check(log == "{\"type\":-1,\"permissions\":65535}", "intermediate file is missing status");

        execute(R"JS(
            const system = new (require('media').System)();
            require('fs').write('sample.dat', 'test');
            const file = system.createStream('sample.dat', 9);
            const buffer = system.createSound(new Uint8Array([116,101,115,116]));
            if (file.getName() !== 'sample.dat' || buffer.getName() !== '' || buffer.getLength() !== 500)
                throw Error('sound metadata');
            const channel = system.playSound(file, true);
            file.release();
            file.release();
            channel.setPosition(123);
            channel.setVolume(0.25);
            channel.setMute(true);
            channel.setPaused(false);
            if (channel.getPosition() !== 123 || channel.getVolume() !== 0.25 || !channel.getMute() ||
                channel.getPaused() || !channel.isPlaying()) throw Error('channel');
            for (const invalid of [() => system.playSound(file), () => system.createSound('sample.dat', 2),
                () => channel.getPosition(2), () => channel.setMute(1), () => channel.setVolume(2),
                () => system.createSound('../sample.dat'), () => system.createSound(new ArrayBuffer(0))]) {
                let rejected = false;
                try { invalid(); } catch (error) { rejected = true; }
                if (!rejected) throw Error('media input');
            }
            channel.stop();
            buffer.release();
            console.log('media');
        )JS");
        check(log == "media", "media file, bytes, handles, channel controls and release");
        bool crosshairEnabled = false, trajectoryEnabled = false;
        bool shulkerEnabled = false;
        ChunkGrid grid;
        std::atomic<unsigned> environmentMode{0}, environmentReads{0};
        std::atomic<uint64_t> screenWorld{9007199254740993ULL};
        std::atomic<bool> inventoryWorldChanged{false};
        const auto inventoryEvents = [&](const cJSON& args) {
            const std::string type = cJSON_GetArrayItem(&args, 1)->valuestring;
            const std::string revision = cJSON_GetArrayItem(&args, 2)->valuestring;
            const std::string cursor = cJSON_GetArrayItem(&args, 3)->valuestring;
            if (revision != "9007199254740993") throw Error("fixture", "unexpected inventory world");
            if (inventoryWorldChanged) return parse(R"({"worldRevision":"9007199254740994"})");
            if (type == "hotbarSelection") {
                if (cursor.empty()) return parse(R"({"worldRevision":"9007199254740993","sequence":"0","dropped":0,"events":[]})");
                if (cursor == "0") return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[
                    {"sequence":"1","previousSlot":0,"slot":2,"source":"hud"}]})");
                if (cursor == "1") return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[]})");
                throw Error("fixture", "unexpected hotbar cursor");
            }
            if (type == "hotbarRefill") {
                if (cursor.empty()) return parse(R"({"worldRevision":"9007199254740993","sequence":"0","dropped":0,"events":[]})");
                if (cursor == "0") return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[
                    {"sequence":"1","fromSlot":12,"toSlot":2,"count":64}]})");
                if (cursor == "1") return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[]})");
                throw Error("fixture", "unexpected refill cursor");
            }
            if (type == "breeding") {
                if (cursor.empty()) return parse(R"({"worldRevision":"9007199254740993","sequence":"0","dropped":0,"events":[]})");
                if (cursor == "0") return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[
                    {"sequence":"1","stage":"loveObserved","species":"minecraft:cow","x":2,"y":64,"z":-3}]})");
                if (cursor == "1") return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[]})");
                throw Error("fixture", "unexpected breeding cursor");
            }
            if (type == "farming") {
                if (cursor.empty()) return parse(R"({"worldRevision":"9007199254740993","sequence":"0","dropped":0,"events":[]})");
                if (cursor == "0") return parse(R"({"worldRevision":"9007199254740993","sequence":"2","dropped":0,"events":[
                    {"sequence":"1","stage":"cleared","crop":"minecraft:wheat","x":2,"y":64,"z":-3},
                    {"sequence":"2","stage":"replanted","crop":"minecraft:wheat","x":2,"y":64,"z":-3}]})");
                if (cursor == "2") return parse(R"({"worldRevision":"9007199254740993","sequence":"2","dropped":0,"events":[]})");
                throw Error("fixture", "unexpected farming cursor");
            }
            if (type == "inventoryServer") {
                if (cursor.empty()) return parse(R"({"worldRevision":"9007199254740993","sequence":"0","dropped":0,"events":[]})");
                if (cursor == "0") return parse(R"({"worldRevision":"9007199254740993","sequence":"3","dropped":0,"events":[
                    {"sequence":"1","stage":"slotUpdated","slot":35,"occupied":true,"runtimeId":-1,"aux":2,"count":7},
                    {"sequence":"2","stage":"replaced"},{"sequence":"3","stage":"slotUpdated","slot":1,"occupied":false,"count":0}]})");
                if (cursor == "3") return parse(R"({"worldRevision":"9007199254740993","sequence":"3","dropped":0,"events":[]})");
                throw Error("fixture", "unexpected server cursor");
            }
            if (type == "sound" || type == "fishingBite" || type == "attack" || type == "swing" ||
                type == "jump" || type == "hurt" || type == "itemRelease") {
                if (cursor.empty()) return parse(R"({"worldRevision":"9007199254740993","sequence":"0","dropped":0,"events":[]})");
                if (cursor == "0") {
                    if (type == "sound")
                        return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[{"sequence":"1","name":"mob.pig.say","spatial":true,"x":1,"y":64,"z":2,"volume":1,"pitch":1}]})");
                    if (type == "fishingBite")
                        return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[{"sequence":"1","event":"bite","entity":42}]})");
                    if (type == "attack")
                        return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[{"sequence":"1","x":3,"y":65,"z":-4}]})");
                    if (type == "swing")
                        return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[{"sequence":"1","source":"attack","x":3,"y":65,"z":-4}]})");
                    if (type == "jump")
                        return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[{"sequence":"1","x":1.5,"y":65.62,"z":-16.1}]})");
                    if (type == "hurt")
                        return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[{"sequence":"1","previousHealth":20,"health":18,"damage":2,"maxHealth":20,"x":1.5,"y":65.62,"z":-16.1}]})");
                    return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[{"sequence":"1","slot":2,"x":1.5,"y":65.62,"z":-16.1}]})");
                }
                if (cursor == "1") return parse(R"({"worldRevision":"9007199254740993","sequence":"1","dropped":0,"events":[]})");
                throw Error("fixture", "unexpected player event cursor");
            }
            if (type != "inventoryUi") throw Error("fixture", "unexpected inventory event type");
            if (cursor.empty()) return parse(R"({"worldRevision":"9007199254740993","sequence":"21","dropped":0,"events":[]})");
            if (cursor == "21") return parse(R"({"worldRevision":"9007199254740993","sequence":"22","dropped":0,"events":[{"sequence":"22","stage":"opened"}]})");
            if (cursor == "22") return parse(R"({"worldRevision":"9007199254740993","sequence":"24","dropped":0,"events":[{"sequence":"23","stage":"slotClicked","slot":35},{"sequence":"24","stage":"closed"}]})");
            if (cursor == "24") return parse(R"({"worldRevision":"9007199254740993","sequence":"24","dropped":0,"events":[]})");
            throw Error("fixture", "unexpected inventory cursor");
        };
        std::string inventoryOwner;
        unsigned retiredInventoryOwners = 0;
        unsigned refillToggles = 0;
        unsigned toolToggles = 0;
        unsigned farmerToggles = 0;
        unsigned breedToggles = 0;
        std::string chestOwner;
        unsigned retiredChestOwners = 0;
        std::string actionOwner;
        unsigned retiredActionOwners = 0;
        unsigned submittedActions = 0;
        Scripts scripts(root / "installed", [] { return true; }, [&](const auto& name, const auto* args) {
            if (name == "$playerActionRetire") {
                check(stringField(args, "owner") == actionOwner, "Player action cleanup carries actual script identity");
                ++retiredActionOwners;
                return object();
            }
            if (name == "$playerAction") {
                const std::string caller = stringField(args, "owner");
                check(caller.starts_with("local-js-"), "Player action calls use runner identity");
                actionOwner = caller;
                const std::string command = stringField(args, "command");
                if (command == "capabilities")
                    return parse(R"({"ready":true,"look":true,"move":true,"jump":true,"mine":true,"place":true,"use":true,"attack":true,"interact":true})");
                if (command == "status" || command == "cancel") {
                    check(stringField(args, "ticket") == "51", "Action ticket preserved");
                    return parse(command == "cancel" ?
                        R"({"ready":true,"ticket":"51","kind":"look","state":"cancelled","reason":null,"worldRevision":"7"})" :
                        R"({"ready":true,"ticket":"51","kind":"look","state":"applied","reason":null,"worldRevision":"7"})");
                }
                check(command == "submit", "Expected player action submit");
                ++submittedActions;
                Json reply = parse(R"({"ready":true,"ticket":"51","state":"queued","reason":null,"worldRevision":"7"})");
                setString(reply.get(), "kind", stringField(args, "kind"));
                return reply;
            }
            if (name == "$rankTools") {
                check(integerField(args, "x") == 1 && integerField(args, "y") == 64 && integerField(args, "z") == -17,
                    "rankTools coordinates preserved");
                return parse(R"({"ready":true,"worldRevision":"7","selectedSlot":2,"bestSlot":4,"block":{"id":"minecraft:stone","x":1,"y":64,"z":-17},"candidates":[{"slot":4,"id":"minecraft:diamond_pickaxe","progress":0.45,"remainingDurability":1200,"count":1,"networkId":15,"hotbar":true}]})");
            }
            if (name == "$chestRetire") {
                check(stringField(args, "owner") == chestOwner, "Chest cleanup carries actual script identity");
                ++retiredChestOwners;
                return object();
            }
            if (name == "$chestPager") {
                const std::string caller = stringField(args, "owner");
                check(caller.starts_with("local-js-"), "Chest calls use runner identity");
                chestOwner = caller;
                const std::string operation = stringField(args, "command");
                if (operation == "status" || operation == "pages") return parse(R"({"ready":true,"session":"91","revision":"92","pageCount":1})");
                if (operation == "page" || operation == "window" || operation == "inventory") {
                    check(stringField(args, "session") == "91", "Chest reads preserve session strings");
                    return parse(R"({"ready":true,"session":"91","revision":"92","index":0,"capacity":27,"slots":[null],"playerSlots":[null]})");
                }
                if (operation == "moveStatus" || operation == "cancel") {
                    check(stringField(args, "ticket") == "93", "Chest task identity preserved");
                    return parse(R"({"ticket":"93","state":"complete","moved":2})");
                }
                check(stringField(args, "session") == "91" && stringField(args, "revision") == "92" &&
                    integerField(args, "count") == 2, "Chest moves preserve page receipt and quantity");
                return parse(R"({"ticket":"93","state":"queued"})");
            }
            if (name == "$inventoryRetire") {
                check(stringField(args, "owner") == inventoryOwner, "Inventory cleanup carries the actual run owner");
                ++retiredInventoryOwners;
                return object();
            }
            if (name == "$inventoryWrite") {
                const std::string owner = stringField(args, "owner");
                check(owner.starts_with("local-js-") && owner != "forged", "Inventory ownership is assigned by the runner");
                inventoryOwner = owner;
                const std::string command = stringField(args, "command");
                if (command == "state") return parse(R"({"state":"complete","ticket":"42","moved":7})");
                if (command == "selectionState")
                    return parse(R"({"state":"observed","ticket":"43","slot":2,"selectedSlot":2,"worldRevision":"7"})");
                if (command == "cancel" || command == "selectionCancel") {
                    Json result = object();
                    setString(result.get(), "state", "cancelled");
                    setString(result.get(), "ticket", stringField(args, "ticket"));
                    return result;
                }
                if (command == "select") {
                    check(stringField(args, "worldRevision") == "7" && integerField(args, "slot") == 2,
                        "Selection uses the legacy snapshot world and physical hotbar slot");
                    return parse(R"({"state":"queued","ticket":"43","slot":2})");
                }
                check(command == "submit" && stringField(args, "worldRevision") == "7", "Inventory submission preserves world identity");
                return parse(R"({"state":"queued","ticket":"42"})");
            }
            if (name == "$inventoryEvents") return inventoryEvents(*args);
            if (name == "$drawView") {
                if (std::to_string(screenWorld.load()) != cJSON_GetArrayItem(args, 1)->valuestring) throw Error("world_changed", "world_changed");
                return parse(R"({"width":1920,"height":1080,"ageMs":15,"worldDrawCount":372,"eye":[12,65,-8],
                    "matrix":[2,0,0,0,0,3,0,0,0,0,-1,-1,0,0,-2,0]})");
            }
            if (name == "$screenWorld") {
                Json result = object();
                setString(result.get(), "revision", std::to_string(screenWorld.load()));
                return result;
            }
            if (Crafting::supports(name)) return crafting.query(name, args, names);
            if (BlockQueries::supports(name) && name != "readScriptEnvironment") {
                auto result = parse(R"({"ready":true,"worldRevision":"7","sample":{"feetBlock":{"x":1,"y":64,"z":-17}}})");
                auto* sample = cJSON_GetObjectItem(result.get(), "sample");
                if (name == "requestBlockAtOffset") {
                    auto* block = cJSON_AddObjectToObject(sample, "block");
                    cJSON_AddNumberToObject(block, "x", cJSON_GetArrayItem(args, 1)->valueint);
                } else if (name == "requestBlockState") {
                    cJSON_AddBoolToObject(sample, "value", true);
                } else if (name == "requestBlockRay") {
                    setString(sample, "state", "clear");
                    cJSON_AddNumberToObject(sample, "endZ", cJSON_GetArrayItem(args, 6)->valuedouble);
                } else if (name == "requestRegionBlocks") {
                    cJSON_AddNumberToObject(sample, "offset", cJSON_GetArrayItem(args, 7)->valueint);
                    cJSON_AddNumberToObject(sample, "limit", cJSON_GetArrayItem(args, 8)->valueint);
                } else if (name == "requestStandingColumns") {
                    cJSON_AddItemToObject(sample, "positions", parse(cJSON_GetArrayItem(args, 1)->valuestring).release());
                    setString(sample, "revision", cJSON_GetArrayItem(args, 2)->valuestring);
                } else if (name == "requestColumnBatch" || name == "requestSurfaceBatch") {
                    const bool surface = name == "requestSurfaceBatch";
                    const auto points = parse(cJSON_GetArrayItem(args, 1)->valuestring);
                    auto* origin = cJSON_AddObjectToObject(sample, "origin");
                    cJSON_AddNumberToObject(origin, "x", 1);
                    cJSON_AddNumberToObject(origin, "z", -17);
                    auto* columns = cJSON_AddArrayToObject(sample, "columns");
                    for (int index = 0; index < cJSON_GetArraySize(points.get()); index += surface ? 3 : 2) {
                        auto* row = cJSON_CreateObject();
                        const bool first = surface && std::string_view(cJSON_GetArrayItem(args, 2)->valuestring) == "0";
                        cJSON_AddNumberToObject(row, "x", cJSON_GetArrayItem(points.get(), index)->valueint + (first ? 1 : 0));
                        cJSON_AddNumberToObject(row, "z", cJSON_GetArrayItem(points.get(), index + (surface ? 2 : 1))->valueint + (first ? -17 : 0));
                        if (surface) {
                            setString(row, "state", first ? "pending" : "surface");
                            if (first) cJSON_AddNumberToObject(row, "nextY", 100);
                            else cJSON_AddNumberToObject(cJSON_AddObjectToObject(row, "surface"), "y", 64);
                        } else cJSON_AddNumberToObject(row, "scanUpperY", 319);
                        cJSON_AddItemToArray(columns, row);
                    }
                } else {
                    const auto points = parse(cJSON_GetArrayItem(args, 1)->valuestring);
                    auto* cells = cJSON_AddArrayToObject(sample, "blocks");
                    for (int index = 0; index < cJSON_GetArraySize(points.get()); index += 3) {
                        auto* cell = cJSON_CreateObject();
                        for (int axis = 0; axis < 3; ++axis)
                            cJSON_AddNumberToObject(cell, std::array{"x", "y", "z"}[axis], cJSON_GetArrayItem(points.get(), index + axis)->valueint);
                        cJSON_AddItemToArray(cells, cell);
                    }
                    cJSON_AddNumberToObject(sample, "fields", name == "requestBlockBatch" ? 0 : cJSON_GetArrayItem(args, 2)->valueint);
                    if (name == "requestWorldBlockBatch") setString(sample, "revision", cJSON_GetArrayItem(args, 3)->valuestring);
                }
                return result;
            }
            if (name == "getItemDisplayName") return parse(R"({"name":"石头"})");
            if (name == "scriptEntityName" || name == "scriptBlockName") {
                const char* id = cJSON_GetArrayItem(args, 1)->valuestring;
                Json result = object();
                if (name == "scriptEntityName") setString(result.get(), "name", names.entity(id));
                else setString(result.get(), "name", names.block(id, cJSON_GetArrayItem(args, 2)->valueint));
                return result;
            }
            if (name == "requestWorldIdentity") return parse(R"({"ready":true,"worldId":"stable:v1:test|0"})");
            if (name == "requestChestMemoryPage") {
                Json result = parse(R"({"ready":true,"worldId":"stable:v1:test|0","entries":[],"hasMore":false})");
                cJSON_AddItemToObject(result.get(), "args", cJSON_Duplicate(args, true));
                return result;
            }
            if (name == "toggleChestMemory") return object();
            if (name == "toggleAutoTool") {
                ++toolToggles;
                return object();
            }
            if (name == "toggleAutoBreed") { ++breedToggles; return object(); }
            if (name == "toggleAutoFarmer") {
                ++farmerToggles;
                return object();
            }
            if (name == "toggleHotbarRefill") {
                ++refillToggles;
                return object();
            }
            if (name == "toggleChunkGrid") {
                grid.setEnabled(!grid.enabled());
                if (grid.enabled()) grid.observe(7, {-0.5f, 65.0f, 32.5f});
                return grid.status();
            }
            if (name == "getChunkGridMode") return grid.status();
            if (name == "configureChunkGridMode") return grid.configure(cJSON_GetArrayItem(args, 1)->valuestring);
            if (name == "$chunkGrid") return grid.page(7, *args);
            if (name == "toggleTrajectoryPreview") {
                trajectoryEnabled = !trajectoryEnabled;
                return object();
            }
            if (name == "$trajectorySnapshot" || name == "$trajectoryLaunchState") {
                if (!trajectoryEnabled) return parse(R"({"ready":false,"reason":"trajectory_disabled"})");
                if (name == "$trajectoryLaunchState")
                    return parse(R"({"ready":true,"worldRevision":"7","kind":"bow","maximumUseTicks":72000,"elapsedUseTicks":1,"remainingUseTicks":71999,"motion":null})");
                return parse(R"({"ready":false,"reason":"trajectory_pending"})");
            }
            if (name == "$building") {
                const std::string command = stringField(args, "command");
                if (command == "settings") return parse(R"({"ready":true,"opacity":0.25,"rangeChunks":12,"outline":true,"visible":false,"layer":{"mode":"all","space":"relative","minY":0,"maxY":0}})");
                if (command == "configure") {
                    const cJSON* patch = cJSON_GetObjectItemCaseSensitive(args, "patch");
                    assert(cJSON_IsObject(patch) && integerField(patch, "rangeChunks") == 8);
                    return parse(R"({"ready":true,"rangeChunks":8})");
                }
                if (command == "targets") {
                    assert(integerField(args, "limit") == 1);
                    const cJSON* minimum = cJSON_GetObjectItemCaseSensitive(args, "minimum");
                    assert(cJSON_GetArrayItem(minimum, 0)->valueint == -5);
                    if (!cJSON_HasObjectItem(args, "cursor"))
                        return parse(R"({"ready":true,"state":"page","worldRevision":"7","planIdentity":"9","nextCursor":"1","targets":[{"x":-5,"y":63,"z":-9,"id":"minecraft:stone","aux":0,"phase":1,"stateful":false}]})");
                    assert(stringField(args, "cursor") == "1" && stringField(args, "plan") == "9" && stringField(args, "world") == "7");
                    return parse(R"({"ready":true,"state":"complete","worldRevision":"7","planIdentity":"9","nextCursor":null,"targets":[]})");
                }
                if (command == "importProgress") return parse(R"({"ready":true,"state":"ready","loaded":true,"revision":"9","blocks":12})");
                if (command == "exportProgress") return parse(R"({"ready":true,"state":"capturing","format":"ibuild","completed":4,"total":12,"error":""})");
                if (command == "exportTravelTarget") return parse(R"({"ready":true,"active":true,"completed":4,"total":12,"target":{"x":1,"y":64,"z":2}})");
                if (command == "printerProgress") return parse(R"({"ready":true,"state":"idle","kind":"build","total":0,"sent":0,"confirmed":0,"blocksPerSecond":20})");
                if (command == "beginExport") {
                    check(integerField(args, "minX") == 0 && integerField(args, "maxX") == 2 && stringField(args, "format") == "ibuild",
                        "beginExport parameters preserved");
                    return parse(R"({"ready":true,"state":"capturing","format":"ibuild","completed":0,"total":27,"error":""})");
                }
                if (command == "cancelExport") return parse(R"({"ready":true,"state":"cancelled","format":"ibuild","completed":0,"total":27,"error":""})");
                return parse(R"({"ready":false,"reason":"building_operation_unavailable"})");
            }
            if (name == "requestAtlasTravelState") return parse(R"({"enabled":true,"ready":true,"layer":10000,"worldSession":7,"layers":[10000,3]})");
            if (name == "toggleCrosshairBlockInfo") crosshairEnabled = !crosshairEnabled;
            if (name == "toggleShulkerPreview") shulkerEnabled = !shulkerEnabled;
            if (name == "getPreviewedShulker") {
                if (!shulkerEnabled) return parse(R"({"ok":false,"error":"feature_disabled"})");
                return parse(R"({"ok":true,"isShulkerBox":true,"source":"held","selectedSlot":2,"items":[{"slot":26,"id":"minecraft:stone","count":4,"aux":2}]})");
            }
            if (name == "getCrosshairTarget") {
                if (!crosshairEnabled) return parse(R"({"ok":false,"error":"feature_disabled"})");
                return parse(R"({"ok":true,"targetType":"block","block":{"id":"minecraft:stone","x":3}})");
            }
            if (name == "getFishingStatistics")
                return parse(R"({"schemaVersion":1,"enabled":true,"reels":2,"items":[]})");
            if (name == "toggleCrosshairBlockInfo" || name == "toggleShulkerPreview" || name == "getFeatureEnabled") {
                std::string_view feature = name;
                if (name == "getFeatureEnabled") feature = cJSON_GetArrayItem(args, 1)->valuestring;
                if (feature == "chunkGrid") return grid.status();
                const bool active = feature == "memoryAtlas" ||
                    ((feature == "crosshairBlockInfo" || feature == "toggleCrosshairBlockInfo") && crosshairEnabled) ||
                    ((feature == "shulkerPreview" || feature == "toggleShulkerPreview") && shulkerEnabled);
                Json result = object();
                cJSON_AddTrueToObject(result.get(), "ready");
                cJSON_AddBoolToObject(result.get(), "enabled", active);
                return result;
            }
            if (name == "requestPlayerInventory" || name == "readScriptInventory") return parse(R"({"ready":true,"schema":1,"selectedSlot":2,"items":[{"slot":2,"id":"minecraft:stone","count":64,"aux":0}],"worldId":"stable:v1:test|0","dimension":0,"generation":7,"worldRevision":"7"})");
            if (name == "$entities") {
                if (cJSON_GetArrayItem(args, 2)->valuestring[0] == '\0') {
                    if (environmentMode == 10) ++environmentReads;
                    return parse(R"({"ready":true,"worldRevision":"9007199254740993","sample":{"entities":[{"key":"1","local":true,"health":19,"x":1.5,"y":65.62,"z":-16.1,"nameTag":null,"identifier":"minecraft:player","bounds":{"min":{"x":1.2,"y":64,"z":-16.4},"max":{"x":1.8,"y":65.8,"z":-15.8}}},{"key":"4294967303","local":false,"health":10,"x":3,"y":65.62,"z":-16.1,"nameTag":"Pig","identifier":"minecraft:pig","bounds":{"min":{"x":2.5,"y":65,"z":-16.6},"max":{"x":3.5,"y":66,"z":-15.6}}}]}})");
                }
                const unsigned reads = ++environmentReads;
                if (reads == 2)
                    return parse(R"({"ready":true,"worldRevision":"9007199254740993","sample":{"entity":{"key":"1","local":true,"health":20,"nameTag":null}}})");
                if (reads == 3) return parse(R"({"ready":true,"worldRevision":"9007199254740993","sample":{"entity":null}})");
                throw Error("world_changed", "world_changed");
            }
            if (name == "readScriptEnvironment" || name == "requestPlayerEnvironment") {
                const auto mode = environmentMode.load();
                const auto reads = ++environmentReads;
                if (mode == 1) return parse(R"({"ready":false,"error":"player_unavailable"})");
                if (mode == 2) return parse(R"({"ready":false,"error":"player_reader_unavailable"})");
                if (mode == 7 && (reads == 4 || reads == 5))
                    return parse(R"({"ready":false,"error":"player_unavailable"})");
                auto result = parse(R"({"ready":true,"schema":1,"worldId":"stable:v1:test|0","dimension":0,"generation":7,"sample":{"x":1.5,"y":65.62,"z":-16.1,"feetY":64,"onGround":true,"headInWater":false,"airTicks":200,"feetBlock":{"x":1,"y":64,"z":-17},"aabb":{"lower":{"x":1.2,"y":64,"z":-16.4},"upper":{"x":1.8,"y":65.8,"z":-15.8}},"timeOfDay":1000,"rainLevel":0.5,"lightningLevel":0.25,"block":{"x":1,"y":64,"z":-17,"id":"minecraft:stone","aux":0,"legacyId":1}}})");
                auto* sample = cJSON_GetObjectItem(result.get(), "sample");
                auto* block = cJSON_GetObjectItem(sample, "block");
                if (mode == 8 || mode == 9 || mode == 10) {
                    if (mode == 9 && reads > 1) throw Error("game_world_changed", "世界已切换");
                    const bool replaced = mode == 10 && reads >= 3;
                    const bool changedWorld = mode == 10 && reads >= 4;
                    setString(result.get(), "worldRevision", changedWorld ? "9007199254740994" : "9007199254740993");
                    setString(sample, "runtimeId", replaced ? "89" : "85");
                    setString(sample, "entityLife", replaced ? "2" : "1");
                    setString(sample, "uniqueId", "79");
                    cJSON_AddNumberToObject(sample, "health", 20 - reads % 2);
                    cJSON_AddNumberToObject(sample, "maxHealth", 20);
                    cJSON_AddBoolToObject(sample, "raining", reads > 1);
                    cJSON_AddBoolToObject(sample, "thundering", false);
                }
                if (mode == 3 || mode == 4) {
                    cJSON_ReplaceItemInObject(sample, "block", cJSON_CreateNull());
                    setString(sample, "blockError", mode == 3 ? "chunk_unloaded" : "block_source_unavailable");
                } else if (name == "readScriptEnvironment") {
                    const char* axes[]{"x", "y", "z"};
                    for (int axis = 0; axis < 3; ++axis) {
                        auto* coordinate = cJSON_GetObjectItem(block, axes[axis]);
                        cJSON_SetNumberValue(coordinate, coordinate->valueint + cJSON_GetArrayItem(args, axis + 1)->valueint);
                    }
                    if (mode == 5) cJSON_SetNumberValue(cJSON_GetObjectItem(block, "x"), 42);
                }
                if (mode == 6 && reads > 1) cJSON_SetNumberValue(cJSON_GetObjectItem(result.get(), "generation"), 8);
                if (mode == 7) {
                    if (reads >= 2) cJSON_SetNumberValue(cJSON_GetObjectItem(sample, "airTicks"), 199);
                    if (reads >= 6) setString(result.get(), "worldRevision", "8");
                }
                return result;
            }
            if (name == "requestPlayerView") return parse(R"({"ready":true,"worldId":"stable:v1:test|0","dimension":0,"generation":7,"worldRevision":"7","sample":{"pitch":1.5,"yaw":-20}})");
            if (name == "requestAim") return parse(R"({"ready":true,"worldRevision":"7","sample":{"kind":"none"}})");
            if (name == "requestAimDetails") return parse(R"({"ready":true,"worldRevision":"7","sample":{"kind":"entity","entity":null,"entityDetails":{"identifier":"minecraft:pig","nameTag":"Pig"}}})");
            if (name == "requestPlayerEffects") return parse(R"({"ready":true,"sample":{"state":"known","effects":[{"id":16,"durationTicks":400}]}})");
            if (name == "requestCameraPerspective") return parse(R"({"ready":true,"sample":{"perspective":"thirdPersonBack","code":1}})");
            if (name == "requestMovementInput") return parse(R"({"ready":true,"sample":{"x":0.5,"z":0,"manualMovement":true}})");
            if (name == "requestMountState") return parse(R"({"ready":true,"sample":{"state":"mounted","mount":{"identifier":"minecraft:pig","position":null}}})");
            if (name == "requestFishingFloat") return parse(R"({"ready":true,"sample":{"state":"none","position":null}})");
            if (name == "requestHudState") return parse(R"({"ready":true,"sample":{"state":"visible"}})");
            if (name == "requestMiningState") return parse(R"({"ready":true,"sample":{"state":"settling","progress":0.5,"target":null}})");
            if (name == "requestItemUseState") return parse(R"({"ready":true,"sample":{"state":"idle","itemId":null}})");
            if (name == "requestInteractionRange") return parse(R"({"ready":true,"sample":{"range":5.5}})");
            return object();
        });
        const std::string snapshot = R"({"ready":true,"selectedSlot":2,"worldId":"world","dimension":0,"generation":9007199254740993,"items":[{"slot":4,"id":"minecraft:stone","aux":1,"count":3},{"slot":2,"id":"minecraft:stone","aux":0,"count":5,"name":"石头"}]})";
        auto inventory = [&](const std::string& name, const Value& arguments) {
            auto request = parse(arguments.dump());
            return Value::parse(encode(InventorySnapshot::query(name, request.get()).get()));
        };
        auto held = inventory("getHeldItem", Value::array({"getHeldItem", snapshot}));
        check(held["ready"].boolean() && held["slot"] == 2 && held["item"]["name"] == "石头", "held snapshot preserves fields");
        auto matches = inventory("findInventoryItems", Value::array({"findInventoryItems", snapshot, "stone", -1}));
        check(matches["ready"].boolean() && matches["count"] == 8 && matches["items"][0]["slot"] == 2, "snapshot namespace wildcard and sorted slots");
        auto summary = inventory("summarizeInventory", Value::array({"summarizeInventory", snapshot}));
        check(summary["emptySlots"].size() == 34 && summary["totals"][0]["aux"] == 0 && summary["held"].dump() == held["item"].dump(), "snapshot totals and empty slots");
        check(inventory("getInventorySlot", Value::array({"getInventorySlot", snapshot, 0}))["item"].is_null(), "empty snapshot slot");
        check(!inventory("getInventorySlot", Value::array({"getInventorySlot", snapshot, 36}))["ready"].boolean(), "snapshot slot range");
        check(!inventory("findInventoryItems", Value::array({"findInventoryItems", snapshot, "bad:id:id", -1}))["ready"].boolean(), "snapshot identifier boundary");
        auto changed = Value::parse(snapshot);
        changed.set("generation", int64_t{9007199254740992LL});
        check(inventory("diffInventory", Value::array({"diffInventory", snapshot, changed.dump()}))["error"] == "inventory_context_changed", "snapshot generation retains int64 precision");
        changed = Value::parse(snapshot);
        changed.set("selectedSlot", 3);
        changed["items"][1].set("count", 6);
        auto changes = inventory("diffInventory", Value::array({"diffInventory", snapshot, changed.dump()}));
        check(changes["ready"].boolean() && changes["previousSelectedSlot"] == 2 && changes["selectedSlot"] == 3 &&
            changes["changes"].size() == 1 && changes["changes"][0]["after"]["count"] == 6, "snapshot diff reports copied before and after");
        for (const auto& invalid : {R"({})", R"({"ready":true,"selectedSlot":0,"items":[{"slot":0,"id":"　","aux":0,"count":1}]})",
            R"({"ready":true,"selectedSlot":0,"items":[{"slot":0,"id":"a","aux":0,"count":1},{"slot":0,"id":"b","aux":0,"count":1}]})"}) {
            check(inventory("diffInventory", Value::array({"diffInventory", invalid, snapshot}))["error"] == "invalid_snapshot", "invalid snapshot diff");
        }
        check(inventory("getHeldItem", Value::array({"getHeldItem", R"({"ready":"TrUe","selectedSlot":0,"items":[]})"}))["ready"].boolean(), "legacy case insensitive ready");
        rejects([&] { inventory("unknown", Value::array({"unknown", "{}"})); }, "unknown snapshot operation");
        auto install = [&](const std::string& name, const std::string& source) {
            publishFile(root / "source.js", source);
            const auto ticket = stringField(scripts.beginImport().get(), "ticket");
            scripts.install(ticket, name, root / "source.js");
        };
        install("hello.js", "console.log('managed')");
        check(scripts.start("hello.js"), "start installed script");
        auto managed = finish(scripts, "hello.js");
        check(managed["state"] == "finished" && managed["log"] == "managed", "managed completion");
        install("crosshair.js", R"JS(
            if (Game.crosshair().error !== 'feature_disabled') throw Error('disabled crosshair');
            if (JsBridge.toggleCrosshairBlockInfo() !== null) throw Error('toggle return type');
            const json = JsBridge.getCrosshairTarget();
            const hit = Game.crosshair();
            if (!Game.featureEnabled('crosshairBlockInfo').enabled || !hit.ok || hit.targetType !== 'block' ||
                hit.block.id !== 'minecraft:stone' || JSON.parse(json).block.x !== 3) throw Error('crosshair target');
            JsBridge.toggleCrosshairBlockInfo();
            if (Game.featureEnabled('crosshairBlockInfo').enabled) throw Error('toggle off');
            const fishing = JSON.parse(JsBridge.getFishingStatistics());
            if (fishing.schemaVersion !== 1 || !fishing.enabled || fishing.reels !== 2 ||
                !Array.isArray(fishing.items)) throw Error('fishing statistics');
            console.log('crosshair passed');
        )JS");
        check(scripts.start("crosshair.js"), "start crosshair lifecycle");
        const Value crosshairRun = finish(scripts, "crosshair.js");
        check(crosshairRun["state"] == "finished" && crosshairRun["log"] == "crosshair passed", "crosshair " + crosshairRun.dump());
        check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(scripts.events().get(), "hudChanged")), "crosshair HUD refresh");
        install("trajectory.js", R"JS(
            const trajectory = require('trajectory');
            if (!Object.isFrozen(trajectory) || trajectory.snapshot().reason !== 'trajectory_disabled')
                throw Error('trajectory disabled');
            if (JsBridge.toggleTrajectoryPreview() !== null) throw Error('trajectory toggle');
            const launch = trajectory.launchState();
            if (!launch.ready || launch.kind !== 'bow' || launch.worldRevision !== '7' ||
                launch.elapsedUseTicks !== 1 || launch.remainingUseTicks !== 71999 || launch.motion !== null ||
                trajectory.snapshot().reason !== 'trajectory_pending') throw Error('trajectory charging');
            JsBridge.toggleTrajectoryPreview();
            if (trajectory.launchState().reason !== 'trajectory_disabled') throw Error('trajectory disabled again');
            console.log('trajectory passed');
        )JS");
        check(scripts.start("trajectory.js"), "start trajectory script");
        const Value trajectoryRun = finish(scripts, "trajectory.js");
        check(trajectoryRun["state"] == "finished" && trajectoryRun["log"] == "trajectory passed",
            "trajectory " + trajectoryRun.dump());
        install("building.js", R"JS(
            const building = require('building');
            if (!Object.isFrozen(building)) throw Error('building freeze');
            const settings = building.projectionSettings();
            if (!settings.ready || settings.opacity !== .25 || settings.rangeChunks !== 12 ||
                settings.layer.mode !== 'all' || settings.visible) throw Error('building settings');
            if (building.configureProjection({rangeChunks:8}).rangeChunks !== 8) throw Error('building configure');
            const minimum = {x:-5,y:63,z:-9}, maximum = {x:-3,y:63,z:-9};
            const first = building.projectionTargets(minimum, maximum, {limit:1});
            if (first.state !== 'page' || !Object.isFrozen(first.next) || first.targets[0].id !== 'minecraft:stone' ||
                Object.hasOwn(first,'nextCursor')) throw Error('building page');
            let rejected = 0;
            for (const after of [{}, null, '1']) {
                try { building.projectionTargets(minimum, maximum, {limit:1,after}); }
                catch (error) { if (error instanceof RangeError) rejected++; else throw error; }
            }
            try { building.projectionTargets(minimum, {x:-2,y:63,z:-9}, {limit:1,after:first.next}); }
            catch (error) { if (error instanceof RangeError) rejected++; else throw error; }
            if (rejected !== 4) throw Error('building invalid continuation');
            const second = building.projectionTargets(minimum, maximum, {limit:1,after:first.next});
            if (second.state !== 'complete' || second.next !== null || second.targets.length) throw Error('building completion');
            if (!building.importProgress().ready || building.importProgress().state !== 'ready') throw Error('importProgress');
            if (!building.exportProgress().ready || building.exportProgress().completed !== 4) throw Error('exportProgress');
            if (!building.exportTravelTarget().active || building.exportTravelTarget().target.y !== 64) throw Error('exportTravelTarget');
            if (!building.printerProgress().ready || building.printerProgress().blocksPerSecond !== 20) throw Error('printerProgress');
            if (building.beginExport({minX:0,minY:64,minZ:0,maxX:2,maxY:66,maxZ:2}).total !== 27) throw Error('beginExport');
            if (building.cancelExport().state !== 'cancelled') throw Error('cancelExport');
            console.log('building passed');
        )JS");
        check(scripts.start("building.js"), "start building script");
        const Value buildingRun = finish(scripts, "building.js");
        check(buildingRun["state"] == "finished" && buildingRun["log"] == "building passed", "building " + buildingRun.dump());
        install("inventory_writes.js", R"JS(
            const inventory = require('inventory');
            if (JsBridge.toggleHotbarRefill() !== null) throw Error('refill toggle return');
            if (JsBridge.toggleAutoTool() !== null) throw Error('auto tool toggle return');
            if (JsBridge.toggleAutoFarmer() !== null) throw Error('auto farmer toggle return');
            if (JsBridge.toggleAutoBreed() !== null) throw Error('auto breed toggle return');
            const bag = {ready:true,worldRevision:'7',selectedSlot:0,items:[
                {slot:12,id:'minecraft:stone',count:16,networkId:101,aux:0},
                {slot:2,id:'minecraft:glass',count:5,networkId:102,aux:0}]};
            const selection = inventory.selectHotbar(bag,2);
            const observed = inventory.selectHotbarStatus(selection.ticket);
            if (selection.state !== 'queued' || observed.state !== 'observed' || observed.selectedSlot !== 2 ||
                observed.worldRevision !== '7' || inventory.cancelHotbarSelection(selection.ticket).state !== 'cancelled')
                throw Error('hotbar selection facade');
            const moved = inventory.move(bag,12,1,16);
            const split = inventory.transfer(bag,12,14,7);
            const swapped = inventory.swap(bag,12,2);
            if (moved.ticket !== '42' || split.state !== 'queued' || swapped.state !== 'queued' ||
                inventory.moveStatus(split.ticket).moved !== 7 || inventory.cancelMove(moved.ticket).state !== 'cancelled')
                throw Error('inventory actions');
            if (inventory.move(bag,12,1,7).error !== 'whole_stack_required' ||
                inventory.move(bag,12,2,16).error !== 'destination_occupied' ||
                inventory.transfer(bag,12,14,17).error !== 'source_insufficient' ||
                inventory.swap(bag,2,12).error !== 'unsupported_slot_range') throw Error('inventory rejection');
            for (const operation of [
                () => inventory.moveStatus(42),
                () => inventory.selectHotbar(bag,9),
                () => inventory.selectHotbar({...bag,ready:false},2),
                () => inventory.moveStatus('0'),
                () => inventory.transfer(bag,12,14,256),
                () => inventory.move({...bag,ready:false},12,1,16)]) {
                let rejected = false;
                try { operation(); } catch (error) { rejected = true; }
                if (!rejected) throw Error('accepted invalid inventory input');
            }
            console.log('inventory writes passed');
        )JS");
        check(scripts.start("inventory_writes.js"), "start inventory write script");
        const Value writesRun = finish(scripts, "inventory_writes.js");
        check(writesRun["state"] == "finished" && writesRun["log"] == "inventory writes passed",
            "inventory writes " + writesRun.dump());
        check(retiredInventoryOwners == 1, "Finished inventory writer releases its native owner");
        check(refillToggles == 1, "Legacy refill toggle reaches the shared control plane synchronously");
        check(toolToggles == 1, "Legacy automatic tool toggle reaches the shared control plane synchronously");
        check(farmerToggles == 1, "Legacy automatic farmer toggle reaches the shared control plane synchronously");
        check(breedToggles == 1, "Legacy automatic breed toggle reaches the shared control plane synchronously");
        install("chunk_grid.js", R"JS(
            const effects = require('visualEffects');
            if (effects.chunkGrid().reason !== 'chunk_grid_disabled' || JsBridge.getChunkGridMode() !== 'both')
                throw Error('default chunk grid');
            if (JsBridge.configureChunkGridMode('junk') || JsBridge.toggleChunkGrid() !== null ||
                !Game.featureEnabled('chunkGrid').enabled) throw Error('grid toggle');
            const grid = effects.chunkGrid({limit: 96});
            if (!grid.ready || grid.total !== 468 || grid.next !== 96 || grid.section.x !== -1 ||
                grid.lines.length !== 96 || grid.lines[0].from.x !== -48) throw Error('grid geometry');
            if (!JsBridge.configureChunkGridMode('surface') || JsBridge.getChunkGridMode() !== 'surface' ||
                effects.chunkGrid({limit: 2}).total !== 0 || effects.chunkGrid({offset: 96, revision: grid.revision}).reason !== 'chunk_grid_changed')
                throw Error('grid mode');
            for (const options of [{offset: 1}, {limit: 97}, {offset: -1}, {revision: 12}]) {
                let invalid = false;
                try { effects.chunkGrid(options); } catch (error) { invalid = error instanceof RangeError; }
                if (!invalid) throw Error('invalid grid page');
            }
            JsBridge.toggleChunkGrid();
            console.log('grid passed');
        )JS");
        check(scripts.start("chunk_grid.js"), "start chunk grid lifecycle");
        const Value gridRun = finish(scripts, "chunk_grid.js");
        check(gridRun["state"] == "finished" && gridRun["log"] == "grid passed", "chunk grid " + gridRun.dump());
        install("shulker.js", R"JS(
            if (Game.shulker().error !== 'feature_disabled') throw Error('disabled shulker');
            if (JsBridge.toggleShulkerPreview() !== null) throw Error('shulker toggle return type');
            const raw = JsBridge.getPreviewedShulker();
            const box = Game.shulker();
            if (!Game.featureEnabled('shulkerPreview').enabled || Game.featureEnabled('crosshairBlockInfo').enabled ||
                !box.ok || !box.isShulkerBox || box.source !== 'held' || box.selectedSlot !== 2 ||
                JSON.parse(raw).items[0].slot !== 26 || box.items[0].count !== 4) throw Error('shulker target');
            JsBridge.toggleShulkerPreview();
            if (Game.featureEnabled('shulkerPreview').enabled) throw Error('shulker toggle off');
            console.log('shulker passed');
        )JS");
        check(scripts.start("shulker.js"), "start shulker lifecycle");
        const Value shulkerRun = finish(scripts, "shulker.js");
        check(shulkerRun["state"] == "finished" && shulkerRun["log"] == "shulker passed", "shulker " + shulkerRun.dump());
        check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(scripts.events().get(), "hudChanged")), "shulker HUD refresh");
        check(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(scripts.events().get(), "hudChanged")), "HUD events drained once");
        install("structure.js", R"JS(
            (async () => {
                const positions = [[-920,-872],[-280,-312],[-824,-712],[4312,2744],[1144,-1304],[136,-248],[-552,1048]];
                for (const [type, [x,z]] of positions.entries()) {
                    const result = await Game.structureCandidate(123456789n, type, x, z);
                    if (!result.ready || result.x !== x || result.z !== z) throw Error('structure type ' + type);
                }
                const negative = await Game.structureCandidate('-123456789', 0, 104, -184);
                if (negative.x !== 104 || negative.z !== -184 || negative.regionX !== 0 || negative.regionZ !== -1)
                    throw Error('negative seed or region');
                const low = await Game.structureCandidate(-9223372036854775808n, 1, -30000000, 30000000);
                const high = await Game.structureCandidate('+9223372036854775807', 6, 7, -1);
                const bad = await Game.structureCandidate('9223372036854775808', 3, 0, 0);
                if (!low.ready || !high.ready || bad.ready || bad.error !== 'invalid_seed') throw Error('seed range');
                if (JsBridge.requestStructureCandidate('1', 7, 0, 0) !== '' ||
                    JsBridge.requestStructureCandidate('1', 0, 30000001, 0) !== '' ||
                    JsBridge.requestStructureCandidate('', 0, 0, 0) !== '') throw Error('structure boundary');
                let invalid = false;
                try { Game.structureCandidate(2 ** 54, 1, 0, 0); } catch (error) { invalid = error instanceof TypeError; }
                if (!invalid) throw Error('unsafe seed');
                console.log('structure candidates');
            })();
        )JS");
        check(scripts.start("structure.js"), "start structure search script");
        const Value structures = finish(scripts, "structure.js");
        check(structures["log"] == "structure candidates", "structure search " + structures.dump());
        install("recipes.js", R"JS(
            (async () => {
                const catalog = await Game.recipeCatalog();
                const page = await Game.stationRecipes('crafting_table');
                const recipe = await Game.recipeById(page.recipes[0].id);
                const item = recipe.output;
                const recipes = await Game.recipes(item.id,item.aux);
                const uses = await Game.uses('minecraft:stone');
                const search = await Game.searchItems('石头');
                const plan = await Game.craftingPlan(item.id,item.aux,7,{ready:true,selectedSlot:0,items:[]});
                if (catalog.recipeCount !== 1511 || !page.ready || recipe.id !== page.recipes[0].id ||
                    !recipes.recipes.some(row => row.id === recipe.id) || uses.total < 1 || search.total < 1 ||
                    !plan.ready || plan.requested !== 7 || 'leftovers' in plan || 'ingredients' in plan.steps[0])
                    throw Error('recipe compatibility');
                if (JsBridge.requestCraftingPlan('bad:id:id',0,1,'{}') !== '' ||
                    JsBridge.requestStationRecipes('crafting_table',0,33) !== '') throw Error('recipe arguments');
                console.log('recipe facade');
            })();
        )JS");
        check(scripts.start("recipes.js"), "start recipe facade script");
        const auto recipeRun = finish(scripts, "recipes.js");
        check(recipeRun["state"] == "finished" && recipeRun["log"] == "recipe facade", "recipe Promise and ticket entry points");
        install("blocks.js", R"JS(
            (async () => {
                const single = await Game.blockAt(1,-2,3);
                const state = await Game.blockState(0,0,0,'lit');
                const batch = await Game.blocksAt([{x:1,y:2,z:3},{x:-1,y:0,z:0}]);
                const details = await Game.blocksAt([{x:0,y:0,z:0}],{properties:['lit','candles'],climate:true,blockEntity:true,hardness:true});
                const absolute = await Game.blocksAtWorld([{x:31,y:64,z:-17}],'7',{properties:['torchFacing']});
                const neighbors = await Game.blockNeighbors(0,0,0);
                const maxRevision = await Game.blocksAtWorld([{x:0,y:0,z:0}],'18446744073709551615');
                const ray = await Game.blockRay({x:1,y:65.62,z:-17},{x:1,y:65.62,z:-1});
                const columns = await Game.columnsAt([{x:1,z:2},{x:0,z:0}]);
                const standing = await require('world').standingColumns([{x:1,y:0,z:2}]);
                const worldStanding = await require('world').standingColumns([{x:31,y:64,z:-17}],{worldRevision:'7'});
                if (standing.sample.positions.join(',') !== '1,0,2' || standing.sample.revision !== '0' ||
                    worldStanding.sample.positions[0] !== 31 || worldStanding.sample.revision !== '7') throw Error('standing facade');
                const surfaces = await Game.columnSurfaces([{x:1,z:2},{x:0,z:0}]);
                const scan = await require('world').scanBlocks({x:0,y:0,z:0},{x:1,y:1,z:1},{worldRevision:'7',offset:2,limit:3});
                if (single.sample.block.x !== 1 || state.sample.value !== true || batch.sample.blocks[1].x !== -1 ||
                    batch.sample.fields !== 0 || details.sample.fields !== 0x1c006 || absolute.sample.fields !== 0x2000 ||
                    absolute.sample.revision !== '7' || neighbors.sample.neighbors.down.y !== -1 ||
                    neighbors.sample.neighbors.east.x !== 1 || maxRevision.sample.revision !== '18446744073709551615' ||
                    ray.sample.state !== 'clear' || ray.sample.endZ !== -1 || columns.sample.columns.length !== 2 ||
                    columns.sample.columns[0].scanUpperY !== 319 || surfaces.sample.columns[0].x !== 2 ||
                    surfaces.sample.columns[1].z !== -17 || surfaces.sample.columns[0].surface.y !== 64 ||
                    surfaces.sample.origin.x !== 1 || scan.sample.offset !== 2 || scan.sample.limit !== 3) throw Error('block facade');
                for (const [name,args] of [
                    ['requestBlockAtOffset',[9,0,0]],['requestBlockState',[0,0,0,'unknown']],
                    ['requestBlockBatch',['[0,0]']],['requestBlockBatch',['[0,0,0.5]']],
                    ['requestBlockDetails',['[0,0,0,1,0,0]',0x8000]],['requestBlockDetails',['[0,0,0]',0x20000]],
                    ['requestWorldBlockBatch',['[0,0,0]',0,'0']],['requestWorldBlockBatch',['[0,0,0]',0,'18446744073709551616']],
                    ['requestWorldBlockBatch',['[0,0,0]',0,'01']],['requestBlockRay',[0,0,0,0,0,0]],
                    ['requestBlockRay',[0,0,0,0,0,16.01]],['requestBlockRay',[30000001,0,0,30000000,0,0]],
                    ['requestColumnBatch',['[0]']],['requestColumnBatch',['[9,0]']],
                    ['requestStandingColumns',['[0,0]','0']],['requestStandingColumns',['[0,9,0]','0']],
                    ['requestStandingColumns',['[0,4097,0]','7']],['requestStandingColumns',['[0,0,0]','01']],
                    ['requestSurfaceBatch',['[0,1,0]','0']],['requestSurfaceBatch',['[0,2048,0]','7']],
                    ['requestSurfaceBatch',['[0,4096,0]','01']],['requestRegionBlocks',[0,0,0,16,0,0,0,64,'7']],
                    ['requestRegionBlocks',[0,0,0,1,1,1,8,64,'7']],['requestRegionBlocks',[0,0,0,1,1,1,0,65,'7']],
                    ['requestRegionBlocks',[0,0,0,1,1,1,0,64,'0']]
                ]) if (JsBridge[name](...args) !== '') throw Error('block boundary '+name);
                for (const fn of [()=>Game.blocksAt([{x:9,y:0,z:0}]),()=>Game.blocksAtWorld([{x:0,y:0,z:0}],7),
                    ()=>Game.blocksAt([{x:0,y:0,z:0}],{properties:['unknown']}),
                    ()=>Game.blocksAt([{x:0,y:0,z:0},{x:1,y:0,z:0}],{blockEntity:true})]) {
                    let rejected=false; try { fn(); } catch (_) { rejected=true; }
                    if (!rejected) throw Error('block helper accepted invalid input');
                }
                console.log('block facade');
            })();
        )JS");
        check(scripts.start("blocks.js"), "start block facade script");
        const auto blockRun = finish(scripts, "blocks.js");
        check(blockRun["state"] == "finished" && blockRun["log"] == "block facade", "legacy block Promise and options");
        install("inventory.js", R"JS(
            const snapshot = JSON.stringify({ready:true,selectedSlot:0,worldId:'world',dimension:0,generation:1,
                items:[{slot:0,id:'minecraft:stone',aux:0,count:7}]});
            const call = (name,...args) => JSON.parse(JsBridge[name](...args));
            if (call('getHeldItem',snapshot).item.count !== 7 || call('getInventorySlot',snapshot,0).item.count !== 7 ||
                call('findInventoryItems',snapshot,'stone',-1).count !== 7 ||
                call('summarizeInventory',snapshot).totals[0].count !== 7 ||
                call('diffInventory',snapshot,snapshot).changes.length !== 0) throw Error('inventory bridge');
            const live = JSON.parse(JsBridge.readScriptInventory());
            if (!live.ready || live.selectedSlot !== 2 || live.items[0].count !== 64) throw Error('synchronous inventory');
            const inventory = require('inventory');
            const source = JSON.parse(snapshot);
            source.items.push({slot:10,id:'minecraft:stone',aux:1,count:3,numericId:5,networkId:10,damage:1,maxDamage:10});
            const inspected = inventory.inspect(source);
            source.items[0].count = 1;
            if (!Object.isFrozen(inspected) || !Object.isFrozen(inspected.slots([0])[0]) || inspected.slots([0,2])[1] !== null ||
                inspected.query(['stone',{id:'stone',aux:1}])[0].count !== 10 || inspected.query(['stone'],'hotbar')[0].count !== 7 ||
                inspected.stats().itemCount !== 10 || inspected.stats('main').usedSlots !== 1 ||
                inspected.emptySlots('hotbar').length !== 8 || inventory.snapshot().items[0].count !== 64) throw Error('inventory inspection');
            for (const invalid of [() => inspected.slots([36]), () => inspected.query(['bad:id:id']),
                () => inspected.query(['stone'],'unknown'), () => inventory.inspect({...source,items:[source.items[0],source.items[0]]})]) {
                let rejected = false;
                try { invalid(); } catch (error) { rejected = true; }
                if (!rejected) throw Error('inventory arguments');
            }
            console.log('inventory synchronous');
        )JS");
        check(scripts.start("inventory.js"), "start snapshot bridge script");
        const auto inventoryRun = finish(scripts, "inventory.js");
        check(inventoryRun["state"] == "finished" && inventoryRun["log"] == "inventory synchronous", "installed script snapshot methods remain synchronous");
        install("item.js", R"JS(
            const {ItemStack} = require('item');
            const empty = new ItemStack();
            if (!empty.isNull() || empty.getIdentifier() !== '' || empty.getName() !== '' || empty.getId() !== 0 ||
                empty.getDamage() !== 0 || empty.getMaxDamage() !== 0 || empty.getAux() !== 0 || empty.getCount() !== 0 ||
                empty.getRemainingDurability() !== 0 || empty.toString() !== '(empty)' || empty.toDebugString() !== 'null')
                throw Error('empty item');
            const source = {id:'minecraft:stone',aux:0,count:64,numericId:1,networkId:7,damage:2,maxDamage:10};
            const stack = ItemStack.from(source);
            source.count = 1;
            if (stack.isNull() || stack.getIdentifier() !== 'minecraft:stone' || stack.getName() !== '石头' ||
                stack.getId() !== 1 || stack.getNetId() !== 7 || stack.getDamage() !== 2 || stack.getMaxDamage() !== 10 ||
                stack.getRemainingDurability() !== 8 || stack.getCount() !== 64 || stack.toString() !== 'minecraft:stone × 64')
                throw Error('item data');
            stack.setAux(65535);
            stack.setCount(255);
            if (JSON.parse(stack.toDebugString()).count !== 255 || stack.getAux() !== 65535) throw Error('item setters');
            for (const invalid of [() => stack.setCount(256), () => stack.setAux(-1),
                () => empty.getNetId(), () => ItemStack.from({id:'minecraft:stone',aux:0,count:1}).getDamage()]) {
                let rejected = false;
                try { invalid(); } catch (error) { rejected = true; }
                if (!rejected) throw Error('item arguments');
            }
            stack.setCount(0);
            stack.setAux(1);
            stack.setCount(1);
            if (!stack.isNull() || stack.getCount() !== 0 || stack.getAux() !== 0 ||
                JsBridge.getItemDisplayName('minecraft:stone',0) !== '石头') throw Error('null item state');
            console.log('item stack');
        )JS");
        check(scripts.start("item.js"), "start item facade script");
        const auto itemRun = finish(scripts, "item.js");
        check(itemRun["state"] == "finished" && itemRun["log"] == "item stack", "legacy ItemStack facade and synchronous name call");

        install("player.js", R"JS(
            const player = require('player').getLocalPlayer();
            if (!require('app').isInGame() || !isInGame() || !Object.isFrozen(player) || player.getPos().x !== 1.5 ||
                !player.isOnGround() || player.isHeadInWater() || player.getAirTicks() !== 200 || player.getDimensionId() !== 0 ||
                Math.abs(player.getSize().y - 1.8) > 1e-6) throw Error('player spatial facade');
            const box = player.getAABB();
            box.lower.y = 123;
            if (player.getAABB().lower.y !== 64) throw Error('AABB ownership');
            if (player.getInventorySize() !== 36 || player.getHotBarSize() !== 9 || player.getSelectItemSlot() !== 2 ||
                player.getCarriedItem().getCount() !== 64 || !player.getInventoryItem(0).isNull() ||
                player.getEmptySlotsCount() !== 35 || player.getFirstEmptySlot() !== 0) throw Error('player inventory facade');
            const world = require('world').getClientWorld();
            if (world.getWorldId() !== 'stable:v1:test|0' || world.getTimeOfDay() !== 1000 || world.getRainLevel() !== 0.5 ||
                world.getLightningLevel() !== 0.25 || world.getDimension('nether') !== null || world.getDimension(1) !== null ||
                world.getDimension('overworld').getDimensionId() !== 0) throw Error('world facade');
            const block = player.getDimension().getBlock({x:2,y:65,z:-18});
            if (!Object.isFrozen(block) || block.getData() !== 0 || block.getNamespace() !== 'minecraft' ||
                block.getIdentifier() !== 'minecraft:stone' || block.getDescriptionName() !== '石头' || block.getLegacyId() !== 1)
                throw Error('block facade');
            for (const invalid of [() => player.getInventoryItem(36), () => player.getArmorItem(4), () => player.getOffhandItem(),
                () => player.getHealth(), () => player.getStatusFlag('3'), () => block.getBlockLight(),
                () => player.getDimension().getBlock({x:10,y:64,z:-17})]) {
                let rejected = false;
                try { invalid(); } catch (error) { rejected = true; }
                if (!rejected) throw Error('unavailable field or argument');
            }
            if (Game.blockName('minecraft:stone') !== '石头' || Game.entityName('minecraft:pig') !== '猪' ||
                Game.entityName('entity.pig.name') !== '猪' || Game.blockName('custom:stone') !== null ||
                Game.entityName('custom:pig') !== null || Game.entityName('infinite_unknown') !== null)
                throw Error('block or entity label');
            for (const invalid of [() => Game.blockName('Stone'), () => Game.blockName('stone', -1),
                    () => Game.blockName('stone', 65536), () => Game.entityName(''), () => Game.entityName('a'.repeat(257))]) {
                let rejected = false;
                try { invalid(); } catch (error) { rejected = true; }
                if (!rejected) throw Error('name argument');
            }
            console.log('player world');
        )JS");
        check(scripts.start("player.js"), "start player facade script");
        const auto playerRun = finish(scripts, "player.js");
        check(playerRun["state"] == "finished" && playerRun["log"] == "player world", "player world and block compatibility");
        const std::vector<std::string> environmentCases{
            "if (isInGame()) throw Error('expected outside world'); console.log('ok')",
            "try { isInGame(); throw Error('accepted'); } catch(e) { if(e.message !== 'player_reader_unavailable') throw e; } console.log('ok')",
            "if(require('player').getLocalPlayer().getDimension().getBlock({x:1,y:64,z:-17}) !== null) throw Error('unloaded'); console.log('ok')",
            "try { require('player').getLocalPlayer().getDimension().getBlock({x:1,y:64,z:-17}); throw Error('accepted'); } catch(e) { if(e.message !== 'block_source_unavailable') throw e; } console.log('ok')",
            "try { require('player').getLocalPlayer().getDimension().getBlock({x:2,y:64,z:-17}); throw Error('accepted'); } catch(e) { if(e.message !== 'player_moved') throw e; } console.log('ok')",
            "const p=require('player').getLocalPlayer(); setTimeout(()=>{ try { p.getPos(); throw Error('accepted'); } catch(e) { if(e.message !== 'world_changed') throw e; } console.log('ok'); },80)"
        };
        for (unsigned index = 0; index < environmentCases.size(); ++index) {
            environmentMode = index + 1;
            environmentReads = 0;
            install("environment.js", environmentCases[index]);
            check(scripts.start("environment.js"), "start environment failure case");
            const auto result = finish(scripts, "environment.js");
            check(result["state"] == "finished" && result["log"] == "ok", "environment availability and world receipt " + std::to_string(index));
        }
        environmentMode = 7;
        environmentReads = 0;
        install("watch-player.js", R"JS(
            const events = [];
            const stop = Game.watchPlayer(['airTicks', 'health', 'airTicks'], event => {
                events.push(event.type);
                if (events.length === 1) {
                    if (event.changed.join(',') !== 'airTicks,health' || event.values.health !== null)
                        throw Error('initial player fields');
                    event.values.airTicks = 199;
                }
                if (events.length === 2 && (event.changed.join(',') !== 'airTicks' || event.values.airTicks !== 199))
                    throw Error('player comparison baseline');
                if (events.length === 4) {
                    if (events.join(',') !== 'initial,changed,unavailable,initial') throw Error('player watcher lifecycle');
                    stop();
                    console.log('player watch passed');
                }
            }, 250);
        )JS");
        check(scripts.start("watch-player.js"), "start player watcher");
        const auto playerWatchRun = finish(scripts, "watch-player.js");
        check(playerWatchRun["state"] == "finished" && playerWatchRun["log"] == "player watch passed" && environmentReads == 6,
            "player watcher deduplicates error and resets on world change");
        environmentMode = 10;
        environmentReads = 0;
        install("entities.js", R"JS(
            const entities = require('entities');
            const view = entities.snapshot({bounds:true, identifiers:true, nameTags:true});
            const actor = view.entities[0];
            if (!view.ready || actor.worldRevision !== '9007199254740993' || actor.health !== 19 || !actor.local ||
                actor.nameTag !== null || actor.identifier !== 'minecraft:player' || actor.bounds.min.x !== 1.2 ||
                !Object.isFrozen(actor.bounds.max) || !Object.isFrozen(view.entities) || !Object.isFrozen(actor) ||
                entities.nearest(view, actor, 1) !== null) throw Error('local snapshot');
            const pig = entities.nearest(view, actor, 2);
            if (pig.key !== "4294967303" || pig.identifier !== "minecraft:pig" || pig.nameTag !== "Pig" ||
                pig.local || pig.worldRevision !== actor.worldRevision) throw Error('non-local snapshot');
            try { entities.refresh(actor); throw Error('expected rate limit'); }
            catch (error) { if (error.message !== 'entity sample limit') throw error; }
            for (const options of [null, "invalid", []]) {
                try { entities.refresh(actor, options); throw Error('accepted invalid refresh options'); }
                catch (error) { if (error.message !== 'invalid entity refresh options') throw error; }
            }
            __sleep(110);
            const current = entities.refresh(actor, {nameTag:true}).entity;
            if (current.health !== 20 || current.key !== actor.key || actor.health !== 19) throw Error('actor refresh');
            __sleep(110);
            if (entities.refresh(actor).entity !== null) throw Error('actor lifetime');
            __sleep(110);
            try { entities.refresh(actor); throw Error('foreign world accepted'); }
            catch (error) { if (error.message !== 'world_changed') throw error; }
            console.log('entities passed');
        )JS");
        check(scripts.start("entities.js"), "start entity reader");
        const Value entityRun = finish(scripts, "entities.js");
        check(entityRun["state"] == "finished" && entityRun["log"] == "entities passed", "entity snapshots " + entityRun.dump());
        environmentMode = 8;
        environmentReads = 0;
        install("events.js", R"JS(
            const events = require('events');
            const types = events.types();
            types.pop();
            if (events.types().length !== 16 || !Game.modules().includes('events')) throw Error('event type catalog');
            function expectFailure(fn, expected) {
                try { fn(); }
                catch (error) { if (error.message === expected) return; throw error; }
                throw Error('accepted ' + expected);
            }
            expectFailure(() => events.subscribe('other', () => {}), 'invalid event subscription');
            expectFailure(() => events.subscribe('weather', null), 'invalid event subscription');
            for (const interval of [49, 50.5, 2001])
                expectFailure(() => events.subscribe('weather', () => {}, interval), 'event interval must be 50..2000 ms');
            const stops = Array.from({length: 5}, () => events.subscribe('weather', () => {}, 2000));
            expectFailure(() => events.subscribe('weather', () => {}), 'event subscription limit');
            for (const stop of stops) if (!stop() || stop()) throw Error('stop semantics');
            const player = require('entities').snapshot().entities[0];
            const first = events.subscribe('entityHealth', e => {
                if (e.type !== 'entityHealth' || e.sequence !== '1' || e.life !== player.key || e.previousHealth !== 19 ||
                    e.health !== 20 || e.maxHealth !== 20 || !e.local || e.identifier !== 'minecraft:player' ||
                    e.x !== 1.5 || e.y !== 65.62 || e.z !== -16.1 || e.worldRevision !== '9007199254740993') throw Error('health');
                e.health = 100;
                if (!first()) throw Error('stop in callback');
            }, 250);
            const second = events.subscribe('entityHealth', e => {
                if (e.sequence !== '1' || e.health !== 20) throw Error('reader isolation');
                second();
            }, 250);
            const weather = events.subscribe('weather', e => {
                if (e.type !== 'weather' || e.sequence !== '1' || !e.raining || e.thundering) throw Error('weather');
                if (first() || second() || !weather()) throw Error('event lifetime');
                console.log('events passed');
            });
        )JS");
        check(scripts.start("events.js"), "start event subscriptions");
        const Value eventRun = finish(scripts, "events.js");
        check(eventRun["state"] == "finished" && eventRun["log"] == "events passed", "event streams " + eventRun.dump());
        environmentMode = 8;
        environmentReads = 0;
        const auto awaitLog = [&](const std::string& name, const std::string& expected) {
            const std::chrono::steady_clock::time_point limit = std::chrono::steady_clock::now() + 3s;
            for (;;) {
                const Value state = row(scripts, name);
                if (state.at("log") == expected) return;
                if (state.at("state") != "running" || std::chrono::steady_clock::now() >= limit)
                    throw std::runtime_error("waiting for script log " + state.dump());
                std::this_thread::sleep_for(5ms);
            }
        };
        install("inventory-ui.js", R"JS(
            const events = require('events');
            const stages = [];
            const first = events.subscribe('inventoryUi', event => {
                if (event.type !== 'inventoryUi' || event.worldRevision !== '9007199254740993') throw Error('ui identity');
                if (event.sequence !== String(22 + stages.length)) throw Error('ui sequence');
                stages.push(event.stage);
                if (event.stage === 'slotClicked') {
                    if (event.slot !== 35) throw Error('ui physical slot');
                    event.slot = -1;
                } else if (Object.hasOwn(event, 'slot')) throw Error('ui menu slot');
                if (event.stage === 'closed' && !first()) throw Error('ui cancellation');
            }, 50);
            let recent = 0;
            const second = events.subscribe('inventoryUi', event => {
                if (event.type === 'closed') {
                    if (event.reason !== 'session_expired' || second() || recent !== 2 ||
                        stages.join(',') !== 'opened,slotClicked,closed') throw Error('ui close');
                    console.log('inventory UI passed');
                    return;
                }
                if (recent === 0 && (event.stage !== 'slotClicked' || event.slot !== 35)) throw Error('ui baseline or isolation');
                if (recent === 1 && event.stage !== 'closed') throw Error('ui transition');
                ++recent;
                if (recent === 2) console.log('inventory UI drained');
            }, 50);
        )JS");
        check(scripts.start("inventory-ui.js"), "start inventory UI subscribers");
        awaitLog("inventory-ui.js", "inventory UI drained");
        check(!scripts.watchingInventory(), "UI events do not start server inventory decoding");
        install("inventory-server.js", R"JS(
            const events = require('events');
            let sequence = 0;
            const stop = events.subscribe('inventoryServer', event => {
                if (event.type === 'closed') {
                    if (event.reason !== 'session_expired' || stop() || sequence !== 3) throw Error('server close');
                    console.log('inventory server passed');
                    return;
                }
                ++sequence;
                if (event.type !== 'inventoryServer' || event.worldRevision !== '9007199254740993' ||
                    event.sequence !== String(sequence)) throw Error('server identity');
                if (sequence === 1 && (event.stage !== 'slotUpdated' || event.slot !== 35 || !event.occupied ||
                    event.runtimeId !== -1 || event.aux !== 2 || event.count !== 7)) throw Error('server item');
                if (sequence === 2 && (event.stage !== 'replaced' || 'slot' in event)) throw Error('server replacement');
                if (sequence === 3) {
                    if (event.slot !== 1 || event.occupied || event.count !== 0 || 'runtimeId' in event || 'aux' in event)
                        throw Error('server empty');
                    console.log('inventory server drained');
                }
            }, 50);
            const cancel = events.subscribe('inventoryServer', () => { throw Error('cancelled reader'); });
            if (!cancel() || cancel()) throw Error('server cancellation');
        )JS");
        check(scripts.start("inventory-server.js"), "start server inventory subscribers");
        awaitLog("inventory-server.js", "inventory server drained");
        check(scripts.watchingInventory(), "The remaining subscriber keeps decoding active");
        inventoryWorldChanged = true;
        const Value uiRun = finish(scripts, "inventory-ui.js");
        check(uiRun["state"] == "finished" && uiRun["log"] == "inventory UI passed",
            "inventory UI independent readers and world switch " + uiRun.dump());
        const Value serverRun = finish(scripts, "inventory-server.js");
        check(serverRun["state"] == "finished" && serverRun["log"] == "inventory server passed" &&
            !scripts.watchingInventory(), "Server subscription closes on world transition " + serverRun.dump());
        inventoryWorldChanged = false;
        install("refill-events.js", R"JS(
            const cancel = require('events').subscribe('hotbarRefill', event => {
                if (event.type !== 'hotbarRefill' || event.worldRevision !== '9007199254740993' ||
                    event.fromSlot !== 12 || event.toSlot !== 2 || event.count !== 64 || 'stage' in event)
                    throw Error('refill event');
                if (!cancel()) throw Error('refill unsubscribe');
                console.log('refill event passed');
            });
        )JS");
        check(scripts.start("refill-events.js"), "start refill observer");
        const Value refillRun = finish(scripts, "refill-events.js");
        check(refillRun["state"] == "finished" && refillRun["log"] == "refill event passed" && !scripts.watchingInventory(),
            "Confirmed refill stream and cancellation " + refillRun.dump());
        install("farming-events.js", R"JS(
            const stages = [];
            const cancel = require('events').subscribe('farming', event => {
                if (event.type !== 'farming' || event.worldRevision !== '9007199254740993' ||
                    event.crop !== 'minecraft:wheat' || event.x !== 2 || event.y !== 64 || event.z !== -3)
                    throw Error('farming event');
                stages.push(event.stage);
                if (stages.length !== 2) return;
                if (stages.join(',') !== 'cleared,replanted' || !cancel()) throw Error('farming stages');
                console.log('farming event passed');
            });
        )JS");
        check(scripts.start("farming-events.js"), "start farming observer");
        const Value farmingRun = finish(scripts, "farming-events.js");
        check(farmingRun["state"] == "finished" && farmingRun["log"] == "farming event passed",
            "Farming confirmed surface events and cancellation " + farmingRun.dump());
        install("breeding-events.js", R"JS(
            const cancel = require('events').subscribe('breeding', event => {
                if (event.type !== 'breeding' || event.stage !== 'loveObserved' || event.species !== 'minecraft:cow' ||
                    event.x !== 2 || event.y !== 64 || event.z !== -3 || event.worldRevision !== '9007199254740993')
                    throw Error('breeding event');
                if (!cancel()) throw Error('breeding unsubscribe');
                console.log('breeding event passed');
            });
        )JS");
        check(scripts.start("breeding-events.js"), "start breeding observer");
        const Value breedingRun = finish(scripts, "breeding-events.js");
        check(breedingRun["state"] == "finished" && breedingRun["log"] == "breeding event passed",
            "Breeding love observation stream and cancellation " + breedingRun.dump());
        install("inventory-stop.js", R"JS(
            const subscribe = require('events').subscribe;
            const cancel = subscribe('inventoryServer', () => {});
            if (!cancel()) throw Error('server unsubscribe');
            setInterval(() => {}, 1000);
            console.log('unsubscribed');
        )JS");
        check(scripts.start("inventory-stop.js"), "start server cancellation");
        awaitLog("inventory-stop.js", "unsubscribed");
        check(!scripts.watchingInventory(), "Last cancellation ends decoding while the script remains active");
        scripts.stop("inventory-stop.js");
        finish(scripts, "inventory-stop.js");
        install("hotbar-events.js", R"JS(
            const cancel = require('events').subscribe('hotbarSelection', event => {
                if (event.type !== 'hotbarSelection' || event.worldRevision !== '9007199254740993' ||
                    event.previousSlot !== 0 || event.slot !== 2 || event.source !== 'hud' || 'stage' in event)
                    throw Error('hotbar event');
                if (!cancel()) throw Error('hotbar unsubscribe');
                console.log('hotbar event passed');
            });
        )JS");
        check(scripts.start("hotbar-events.js"), "start hotbar observer");
        const Value hotbarRun = finish(scripts, "hotbar-events.js");
        check(hotbarRun["state"] == "finished" && hotbarRun["log"] == "hotbar event passed" && !scripts.watchingHotbar(),
            "Hotbar events retain legacy fields and release their observer " + hotbarRun.dump());
        install("hotbar-stop.js", R"JS(
            require('events').subscribe('hotbarSelection', () => {}, 2000);
            setInterval(() => {}, 1000);
            console.log('hotbar observer running');
        )JS");
        check(scripts.start("hotbar-stop.js"), "start stoppable hotbar observer");
        awaitLog("hotbar-stop.js", "hotbar observer running");
        check(scripts.watchingHotbar(), "A live hotbar subscriber enables native selection observation");
        scripts.stop("hotbar-stop.js");
        finish(scripts, "hotbar-stop.js");
        check(!scripts.watchingHotbar(), "Script stop releases remaining hotbar observers");
        check(scripts.start("inventory-server.js"), "restart server reader");
        awaitLog("inventory-server.js", "inventory server drained");
        scripts.stop("inventory-server.js");
        finish(scripts, "inventory-server.js");
        check(!scripts.watchingInventory(), "Stopping a script releases active server readers");
        environmentMode = 9;
        environmentReads = 0;
        install("events-closed.js", R"JS(
            const stop = require('events').subscribe('entityHealth', event => {
                if (event.type !== 'closed' || event.reason !== 'session_expired' || stop()) throw Error('session close');
                console.log('closed');
            }, 50);
        )JS");
        check(scripts.start("events-closed.js"), "start event world switch");
        const Value closedRun = finish(scripts, "events-closed.js");
        check(closedRun["state"] == "finished" && closedRun["log"] == "closed", "event world switch " + closedRun.dump());
        environmentMode = 8;
        environmentReads = 0;
        const auto scene = [&](std::string_view since = "") {
            return Value::parse(encode(scripts.screen(since).get()));
        };
        const game::CameraSnapshot::View renderView{{12,65,-8}, {2,0,0,0,0,3,0,0,0,0,-1,-1,0,0,-2,0}};
        std::vector<render::Primitive> geometry;
        const auto renderFrame = [&](const std::optional<game::PlayerEnvironment::Anchor>& player = {},
            std::span<const game::PlayerEnvironment::EntityAnchor> entities = {}) {
            scripts.renderWorld(screenWorld.load(), renderView, {40,20,800,600}, {1000,800}, player, geometry, entities);
        };
        install("screen.js", R"JS(
            const labels = require('labels'), draw = require('draw');
            if (!JsBridge.activateScriptLabels() || draw.entities !== require('entities').snapshot) throw Error('bridge');
            const a = {x:.25,y:.5}, b = {x:.75,y:.5}, c = {x:.5,y:.25};
            const camera = draw.view();
            const target = {x:13,y:66,z:-12};
            const point = camera.project(target);
            const restored = camera.unproject(point, point.depth);
            const ray = camera.ray({x:.5,y:.5});
            if (camera.width !== 1920 || camera.height !== 1080 || camera.ageMs !== 15 || camera.worldDrawCount !== 372 ||
                !point.visible || point.x !== .75 || point.y !== .125 || point.depth !== .75 ||
                restored.x !== 13 || restored.y !== 66 || restored.z !== -12 || ray.origin.z !== -8 || ray.direction.z !== -1 ||
                camera.project({x:12,y:65,z:4}) !== null || camera.unproject(point, 1) !== null) throw Error('view projection');
            const view = draw.entities();
            const label = labels.begin(view).screen(a, '探险 🗺', {size:19.5,color:'#12345678'});
            function reject(fn) {
                let rejected = false;
                try { fn(); } catch (error) { rejected = true; }
                if (!rejected) throw Error('invalid label or primitive accepted');
            }
            for (const text of ['   ', 'first\nsecond', 'x\u0085', '\ud800', '😀'.repeat(65)])
                reject(() => label.screen(a, text));
            reject(() => label.screen(a, 'a', {size:49}));
            reject(() => label.screen(a, 'a', {color:'#123'}));
            reject(() => label.screen({x:1.1,y:0}, 'a'));
            reject(() => labels.begin({...view, worldRevision:'old'}));
            reject(() => label.present(15));
            reject(() => label.present(30001));
            const full = labels.begin();
            for (let i = 0; i < 12; ++i) full.screen(a, '😀'.repeat(64));
            reject(() => full.screen(a, 'overflow'));
            const triangle = draw.mesh([a,b,c],[0,1,2]);
            const lines = draw.begin().screenLine(a,b,'#aa5500',5).screenTriangle(a,b,c,'#00ff00')
                .screenPath([a,b,c],'#ffffff',2,true).strokeRect(a,b).rect(a,c,'#ffffff')
                .screenQuadraticCurve(a,b,c,{segments:2}).screenDashedLine(a,b,{dash:.25,gap:.25})
                .screenArc(a,.1,{segments:3}).screenMesh(triangle);
            if (lines.count() !== 21 || label.count() !== 1) throw Error('wrong count');
            reject(() => lines.screenPath(Array(193).fill(a)));
            reject(() => lines.screenLine(a,b,'#ff00ff',0));
            const lo = {x:1,y:3,z:4}, hi = {x:3,y:4,z:6};
            const middle = {x:1,y:4,z:5};
            lines.line(lo,hi,'#23456789',4).triangle(lo,hi,middle,'#ffffff').quad(lo,hi,middle,lo,'#ffffff')
                .box(lo,hi).solidBox(lo,hi,'#ff3344').ring(lo,1,'#ffffff',2,4).disk(hi,2,'#ffffff',4)
                .arc(lo,1,{segments:4,plane:'xy'}).quadraticCurve(lo,middle,hi,{segments:2})
                .path([lo,hi,middle]).dashedLine(lo,hi,{dash:1,gap:1}).mesh(triangle,{offset:lo,rotation:{y:Math.PI/2}});
            if (lines.count() !== 72) throw Error('geometry count '+lines.count());
            reject(() => lines.line(a,b));
            reject(() => lines.arc(lo,1,{plane:'xyz'}));
            reject(() => lines.box(lo,{...hi,z:Infinity}));
            a.x = .9;
            label.present(30000);
            reject(() => full.present(30000));
            lines.present(30000);
            console.log('drawn');
            setTimeout(() => {
                labels.begin().screen(b, '第二批').present(30000);
                draw.clear();
                console.log('updated');
            }, 250);
        )JS");
        check(scripts.start("screen.js"), "start script screen");
        awaitLog("screen.js", "drawn");
        const Value firstFrame = scene();
        check(scripts.drawingWorld(), "World drawing activates rendering");
        renderFrame();
        check(geometry.size() == 51 && geometry.front().color == 0x89234567 && geometry.front().width == 4 &&
            geometry.front().points[5] == 6 && geometry[1].triangle && geometry.back().points[2] == 3.75,
            "Mixed world primitives, color, 3D mesh rotation and translation");
        const Value& label = firstFrame.at("labels").at(0).at(0);
        check(label.at("text") == "探险 🗺" && label.at("x") == .25 && label.at("size") == 19.5 &&
            label.at("color") == 0x78123456, "copied Unicode label, ARGB conversion and rejected replacement");
        const Value& primitives = firstFrame.at("drawing").at(0);
        check(primitives.size() == 21 && primitives[0]["points"][0] == .25 && primitives[0]["width"] == 5 &&
            primitives[0]["color"] == 0xffaa5500 && primitives[1]["points"].size() == 6, "screen geometry");
        check(scene(firstFrame.at("version").string()).size() == 1, "reuse screen data until changed");
        awaitLog("screen.js", "updated");
        const Value secondFrame = scene();
        renderFrame();
        check(!scripts.drawingWorld() && geometry.empty(), "Clearing mixed batch stops rendering");
        check(secondFrame["labels"][0][0]["text"] == "第二批" && secondFrame["drawing"].empty(), "replace labels and clear drawing");
        install("second-screen.js", R"JS(
            require('labels').begin().screen({x:.1,y:.1}, 'other').present(30000);
            require('draw').begin().line({x:0,y:0,z:0},{x:1,y:1,z:1}).present(30000);
            console.log('second');
        )JS");
        check(scripts.start("second-screen.js"), "second visual owner");
        awaitLog("second-screen.js", "second");
        check(scene()["labels"].size() == 2, "independent script screen owners");
        check(scripts.stop("screen.js") && scene()["labels"].size() == 1, "stop removes own label immediately");
        finish(scripts, "screen.js");
        screenWorld = 9007199254740994ULL;
        renderFrame();
        check(geometry.empty() && !scripts.drawingWorld(), "World revision invalidates GLES geometry");
        check(scene()["labels"].empty(), "world revision invalidates visuals");
        scripts.stop("second-screen.js");
        finish(scripts, "second-screen.js");
        install("screen-expiry.js", R"JS(
            const label = require('labels').begin().screen({x:0,y:1}, 'short');
            try { label.present(1000); throw Error('stale screen'); }
            catch (error) { if (error.code !== 'world_changed') throw error; }
            console.log('stale');
        )JS");
        check(scripts.start("screen-expiry.js") && finish(scripts, "screen-expiry.js")["log"] == "stale", "reject stale world");
        screenWorld = 9007199254740993ULL;
        install("anchors.js", R"JS(
            const labels = require('labels'), draw = require('draw');
            const view = draw.entities();
            const actor = view.entities[0];
            const offset = {x:0,y:0,z:-4};
            labels.begin(view).world({x:13,y:66,z:-12}, 'world').player(offset, 'feet')
                .entity(actor, offset, 'actor').world({x:12,y:65,z:0}, 'behind').present(30000);
            draw.followEntity(actor).line(offset, {x:1,y:0,z:-4}).present(30000);
            console.log('anchors');
            setTimeout(() => {
                draw.followPlayer().line(offset, {x:1,y:0,z:-4}).present(30000);
                console.log('follow player');
            }, 250);
        )JS");
        check(scripts.start("anchors.js"), "start anchored labels and geometry");
        awaitLog("anchors.js", "anchors");
        renderFrame(game::PlayerEnvironment::Anchor{{{12,66,-8},64},1});
        const Value projected = scene().at("labels").at(0);
        check(projected.size() == 3 && projected[0]["text"] == "world" && projected[1]["text"] == "feet" &&
            projected[2]["text"] == "actor" && projected[0]["x"] == .64 &&
            projected[1]["y"].number() > projected[2]["y"].number(),
            "Viewport projection, clip rejection and separate foot and actor origins");
        check(geometry.size() == 1 && geometry.front().points[1] == 66, "Geometry follows the observed entity");
        renderFrame(game::PlayerEnvironment::Anchor{{{12,66,-8},64},2});
        check(geometry.empty() && scene().at("labels").at(0).size() == 2, "Replaced entity invalidates anchors");
        awaitLog("anchors.js", "follow player");
        renderFrame(game::PlayerEnvironment::Anchor{{{12,66,-8},64},2});
        check(geometry.size() == 1 && geometry.front().points[1] == 64, "Geometry follows player's feet");
        scripts.clearProjectedLabels();
        check(scene().at("labels").empty(), "Pause clears projected labels");
        scripts.stop("anchors.js");
        finish(scripts, "anchors.js");
        install("outline.js", R"JS(
            const draw = require('draw');
            const actor = draw.entities().entities[0];
            draw.outline(actor, {color:'#ff0000', width:3, ms:30000});
            console.log('outlined');
        )JS");
        check(scripts.start("outline.js"), "start entity outline drawing");
        awaitLog("outline.js", "outlined");
        renderFrame(game::PlayerEnvironment::Anchor{{{12,66,-8},64},1});
        check(geometry.size() == 12 && geometry.front().color == 0xffff0000 && geometry.front().width == 3,
            "Observed entity bounds draw an anchored twelve-edge outline");
        scripts.stop("outline.js");
        renderFrame();
        finish(scripts, "outline.js");
        check(scripts.remove("outline.js"), "release completed outline fixture slot");
        install("remote-anchor.js", R"JS(
            const draw = require('draw');
            const view = draw.entities();
            const actor = view.entities[1];
            require('labels').begin(view).entity(actor, {x:0,y:0,z:-4}, 'remote').present(30000);
            draw.followEntity(actor).line({x:0,y:0,z:-4}, {x:1,y:0,z:-4}).present(30000);
            console.log('remote anchored');
        )JS");
        check(scripts.start("remote-anchor.js"), "start non-local entity anchors");
        awaitLog("remote-anchor.js", "remote anchored");
        constexpr uint64_t remoteKey = 4294967303ULL;
        check(scripts.drawingEntityKeys(screenWorld.load()) == std::vector<uint64_t>{remoteKey},
            "Render requests each same-world non-local key once");
        const std::array<game::PlayerEnvironment::EntityAnchor, 1> remote{{{remoteKey, {12, 65, -8}}}};
        renderFrame({}, remote);
        check(geometry.size() == 1 && geometry.front().points[1] == 65 &&
            scene()["labels"][0][0]["text"] == "remote", "Non-local label and geometry anchor");
        renderFrame();
        check(geometry.empty() && scene()["labels"].empty(), "Missing non-local sample clears its drawing");
        scripts.stop("remote-anchor.js");
        finish(scripts, "remote-anchor.js");
        install("screen-expiry.js", "require('labels').begin().screen({x:.5,y:.1}, 'short').present(80)");
        const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
        check(scripts.start("screen-expiry.js") && finish(scripts, "screen-expiry.js")["state"] == "finished" &&
            std::chrono::steady_clock::now() - started >= 80ms && scene()["labels"].empty(), "labels keep script alive until expiry");
        check(screenActivations >= 6, "screen wakeups");
        environmentMode = 0;

        std::atomic<unsigned> samples{0};
        Scripts watcher(root / "watched", [] { return true; }, [&](const auto& name, const auto*) {
            if (name != "requestPlayerInventory") throw std::runtime_error("unexpected watcher API");
            const auto sample = ++samples;
            auto result = parse(R"({"ready":true,"selectedSlot":2,"items":[{"slot":2,"id":"minecraft:stone","count":64,"aux":0}],"worldId":"world","dimension":0,"generation":7})");
            cJSON_SetNumberValue(cJSON_GetObjectItem(cJSON_GetArrayItem(cJSON_GetObjectItem(result.get(), "items"), 0), "count"), 63 + sample);
            return result;
        });
        auto watcherTicket = stringField(watcher.beginImport().get(), "ticket");
        publishFile(root / "watcher.js", R"JS(
            let events = 0;
            const stop = Game.watchInventory(event => {
                ++events;
                if (events === 1) {
                    if (event.type !== 'initial') throw Error('initial inventory event');
                    event.inventory.items[0].count = 999;
                    event.inventory.selectedSlot = 8;
                    event.inventory.worldId = 'mutated';
                    event.inventory.generation = 999;
                } else {
                    if (events !== 2 || event.type !== 'changed' || event.delta.changes[0].before.count !== 64 ||
                        event.delta.changes[0].after.count !== 65 || event.delta.previousSelectedSlot !== 2)
                        throw Error('mutated watcher baseline');
                    stop();
                    setTimeout(() => console.log('watcher stopped'), 300);
                }
            }, 250);
        )JS");
        watcher.install(watcherTicket, "watcher.js", root / "watcher.js");
        check(watcher.start("watcher.js"), "start inventory watcher");
        const auto watched = finish(watcher, "watcher.js");
        check(watched["state"] == "finished" && watched["log"] == "watcher stopped" && samples == 2,
            "watcher baseline survives callback mutation and stop cancels future samples");
        samples = 0;
        Scripts delayed(root / "delayed", [] { return true; }, [&](const auto&, const auto*) {
            ++samples;
            std::this_thread::sleep_for(150ms);
            return parse(R"({"ready":true,"selectedSlot":2,"items":[],"worldId":"world","dimension":0,"generation":7})");
        });
        watcherTicket = stringField(delayed.beginImport().get(), "ticket");
        publishFile(root / "watcher.js", R"JS(
            let events = 0;
            const stop = Game.watchInventory(() => { ++events; }, 250);
            setTimeout(stop, 40);
            setTimeout(() => {
                if (events !== 0) throw Error('stopped watcher delivered in-flight result');
                console.log('in-flight watcher stopped');
            }, 400);
        )JS");
        delayed.install(watcherTicket, "watcher.js", root / "watcher.js");
        check(delayed.start("watcher.js"), "start delayed inventory watcher");
        const auto delayedRun = finish(delayed, "watcher.js");
        check(delayedRun["state"] == "finished" && delayedRun["log"] == "in-flight watcher stopped" && samples == 1,
            "watcher stop suppresses an in-flight result");
        unsigned inspections = 0;
        Scripts inspection(root / "inspection", [] { return true; }, [&](const auto& name, const auto* args) {
            ++inspections;
            if (name.starts_with("requestInventory")) {
                check(cJSON_GetArrayItem(args, 1)->valueint == 35, "Inventory inspection legacy slot");
                if (name == "requestInventoryEnchantments")
                    return parse(R"({"ready":true,"worldRevision":"7","sample":{"slot":35,"occupied":false,"count":0,"hasEnchantmentData":null,"levels":null,"entries":null,"hasGlint":null}})");
                if (name == "requestInventoryRarity")
                    return parse(R"({"ready":true,"worldRevision":"7","sample":{"slot":35,"occupied":false,"count":0,"rarity":null}})");
                if (name == "requestInventoryCustomName")
                    return parse(R"({"ready":true,"worldRevision":"7","sample":{"slot":35,"occupied":false,"id":null,"customName":null}})");
                if (name == "requestInventoryUseProperties")
                    return parse(R"({"ready":true,"worldRevision":"7","sample":{"slot":35,"occupied":false,"animation":null,"maxUseTicks":null}})");
                if (name == "requestInventoryStackInfo") {
                    const auto second = cJSON_GetArrayItem(args, 2)->valueint;
                    check(second == -1 || second == 0, "Optional second stack slot preserves legacy sentinel");
                    return parse(second == -1 ?
                        R"({"ready":true,"worldRevision":"7","sample":{"first":{"slot":35,"occupied":false,"count":0},"second":null,"canStack":null}})" :
                        R"({"ready":true,"worldRevision":"7","sample":{"first":{"slot":35,"occupied":false,"count":0},"second":{"slot":0,"occupied":false,"count":0},"canStack":null}})");
                }
                if (name == "requestInventoryBlockMapping")
                    return parse(R"({"ready":true,"worldRevision":"7","sample":{"slot":35,"state":"empty","itemId":null,"blockRuntimeId":null,"block":null}})");
                if (name == "requestInventoryBlockRestrictions")
                    return parse(R"({"ready":true,"worldRevision":"7","sample":{"slot":35,"occupied":false,"id":null,"canPlaceOn":null,"canDestroy":null}})");
                if (name == "requestInventoryShulkerContents")
                    return parse(R"({"ready":true,"worldRevision":"7","sample":{"slot":35,"isShulkerBox":false,"outer":null,"items":null}})");
                if (name == "requestInventoryCrossbowCharge")
                    return parse(R"({"ready":true,"worldRevision":"7","sample":{"slot":35,"state":"empty","itemId":null,"charged":null}})");
            }
            if (name != "requestEquipmentInspection") throw std::runtime_error("unexpected inspection API");
            const auto group = cJSON_GetArrayItem(args, 1)->valueint, slot = cJSON_GetArrayItem(args, 2)->valueint;
            if (group == 1 && slot == 3)
                return parse(R"({"ready":true,"worldRevision":"7","sample":{"error":"equipment_inspection_unavailable"}})");
            check((group == 1 && slot == 0) || (group == 2 && slot == 1), "Inspection legacy group and slot arguments");
            auto result = parse(R"({"ready":true,"worldRevision":"7","sample":{"region":"armor","slot":0,"item":{"id":"minecraft:iron_helmet","customName":null,"enchantments":{"hasEnchantmentData":false,"levels":{"efficiency":0,"silkTouch":0,"fortune":0},"entries":[]},"useProperties":{"animation":0,"maxUseTicks":0},"hasGlint":false,"rarity":{"base":0,"effective":0,"tint":16777215}}}})");
            if (group == 2) {
                auto* sample = cJSON_GetObjectItem(result.get(), "sample");
                cJSON_SetValuestring(cJSON_GetObjectItem(sample, "region"), "offhand");
                cJSON_SetNumberValue(cJSON_GetObjectItem(sample, "slot"), 1);
                cJSON_ReplaceItemInObjectCaseSensitive(sample, "item", cJSON_CreateNull());
            }
            return result;
        });
        auto inspectionTicket = stringField(inspection.beginImport().get(), "ticket");
        publishFile(root / "inspection.js", R"JS(
            const inventory = require('inventory');
            for (const args of [[0,0],[1,-1],[1,4],[2,0],[3,1]])
                if (JsBridge.requestEquipmentInspection(...args) !== '') throw Error('inspection boundary');
            for (const args of [['armor',4],['offhand',1],['all']]) {
                let rejected = false;
                try { inventory.inspectEquipment(...args); } catch { rejected = true; }
                if (!rejected) throw Error('inspection arguments');
            }
            for (const [method, bridge] of [['enchantments','requestInventoryEnchantments'],['rarity','requestInventoryRarity'],
                    ['customName','requestInventoryCustomName'],['useProperties','requestInventoryUseProperties'],
                    ['blockMapping','requestInventoryBlockMapping'],['blockRestrictions','requestInventoryBlockRestrictions'],
                    ['shulkerContents','requestInventoryShulkerContents'],['crossbowCharge','requestInventoryCrossbowCharge']]) {
                for (const slot of [-1,36]) {
                    if (JsBridge[bridge](slot) !== '') throw Error('inventory inspection boundary');
                    let rejected = false;
                    try { inventory[method](slot); } catch (error) { rejected = error instanceof RangeError; }
                    if (!rejected) throw Error('inventory inspection wrapper boundary');
                }
            }
            for (const args of [[-1,-1],[36,-1],[0,-2],[0,36],[0,0]])
                if (JsBridge.requestInventoryStackInfo(...args) !== '') throw Error('stack boundary');
            for (const args of [[-1],[36],[0,-1],[0,36],[0,0]]) {
                let rejected = false;
                try { inventory.stackInfo(...args); } catch (error) { rejected = error instanceof RangeError; }
                if (!rejected) throw Error('stack wrapper boundary');
            }
            (async () => {
                const armor = await inventory.inspectEquipment('armor', 0);
                if (!armor.ready || armor.worldRevision !== '7' || armor.sample.region !== 'armor' ||
                    armor.sample.item.rarity.tint !== 16777215 || armor.sample.item.customName !== null) throw Error('armor details');
                const hand = await inventory.inspectEquipment('offhand');
                if (!hand.ready || hand.sample.region !== 'offhand' || hand.sample.slot !== 1 || hand.sample.item !== null) throw Error('offhand details');
                const missing = await inventory.inspectEquipment('armor', 3);
                if (missing.ready || missing.error !== 'equipment_inspection_unavailable') throw Error('inspection unavailable');
                for (const [method, field] of [['enchantments','entries'],['rarity','rarity'],['customName','customName'],
                        ['useProperties','maxUseTicks'],['blockRestrictions','canPlaceOn']]) {
                    const detail = await inventory[method](35);
                    if (!detail.ready || detail.worldRevision !== '7' || detail.sample.slot !== 35 ||
                        detail.sample.occupied !== false || detail.sample[field] !== null) throw Error('inventory details');
                }
                const stack = await inventory.stackInfo(35);
                const pair = await inventory.stackInfo(35, 0);
                if (!stack.ready || stack.sample.first.slot !== 35 || stack.sample.second !== null ||
                    !pair.ready || pair.sample.second.slot !== 0 || pair.sample.canStack !== null) throw Error('stack result');
                const mapping = await inventory.blockMapping(35);
                const shulker = await inventory.shulkerContents(35);
                const charge = await inventory.crossbowCharge(35);
                if (mapping.sample.state !== 'empty' || mapping.sample.blockRuntimeId !== null ||
                    shulker.sample.isShulkerBox !== false || shulker.sample.outer !== null ||
                    charge.sample.state !== 'empty' || charge.sample.charged !== null) throw Error('inventory detail result');
                console.log('equipment inspection passed');
            })();
        )JS");
        inspection.install(inspectionTicket, "inspection.js", root / "inspection.js");
        check(inspection.start("inspection.js"), "start equipment inspection script");
        const auto inspectionRun = finish(inspection, "inspection.js");
        check(inspectionRun["state"] == "finished" && inspectionRun["log"] == "equipment inspection passed" && inspections == 13,
            "Inspection bridge, promise results and unavailable equipment preserve legacy API");
        samples = 0;
        Scripts equipment(root / "equipment", [] { return true; }, [&](const auto& name, const auto* args) {
            if (name != "requestEquipment" || cJSON_GetArrayItem(args, 1)->valueint != 3)
                throw std::runtime_error("unexpected equipment API");
            const auto index = ++samples;
            if (index <= 2) return parse(R"({"ready":true,"worldRevision":"7","sample":{"error":"equipment_unavailable"}})");
            auto result = parse(R"({"ready":true,"worldId":"world","dimension":0,"generation":7,"worldRevision":"7","sample":{"armor":[null,null,null,null],"offhand":null}})");
            if (index >= 5) cJSON_ReplaceItemInArray(cJSON_GetObjectItem(cJSON_GetObjectItem(result.get(), "sample"), "armor"), 2,
                cJSON_Parse(R"({"id":"minecraft:iron_chestplate","count":1,"aux":0})"));
            if (index == 6) cJSON_SetValuestring(cJSON_GetObjectItem(result.get(), "worldRevision"), "8");
            return result;
        });
        watcherTicket = stringField(equipment.beginImport().get(), "ticket");
        publishFile(root / "equipment.js", R"JS(
            const inventory = require('inventory');
            for (const invalid of [0, 4]) if (JsBridge.requestEquipment(invalid) !== '') throw Error('equipment group boundary');
            try { inventory.equipment('main'); throw Error('missing equipment group error'); }
            catch (error) { if (!(error instanceof RangeError)) throw error; }
            let events = 0;
            const stop = inventory.watchEquipment('all', event => {
                ++events;
                if (events === 1) {
                    if (event.type !== 'unavailable' || event.error !== 'equipment_unavailable') throw Error('equipment unavailable');
                } else if (events === 2) {
                    if (event.type !== 'initial' || event.changed.armor.length !== 4 || !event.changed.offhand) throw Error('initial equipment');
                    event.equipment.sample.armor[2] = {id: 'modified'};
                    event.equipment.worldRevision = 'modified';
                } else if (events === 3) {
                    if (event.type !== 'changed' || String(event.changed.armor) !== '2' || event.changed.offhand) throw Error('equipment changes');
                } else {
                    if (events !== 4 || event.type !== 'initial' || event.equipment.worldRevision !== '8') throw Error('equipment revision');
                    stop();
                    setTimeout(() => console.log('equipment watcher stopped'), 300);
                }
            }, 250);
        )JS");
        equipment.install(watcherTicket, "equipment.js", root / "equipment.js");
        check(equipment.start("equipment.js"), "start equipment watcher");
        const auto equipmentRun = finish(equipment, "equipment.js");
        check(equipmentRun["state"] == "finished" && equipmentRun["log"] == "equipment watcher stopped" && samples == 6,
            "equipment watcher deduplicates unavailable, preserves baseline and observes world revision");
        samples = 0;
        watcherTicket = stringField(delayed.beginImport().get(), "ticket");
        publishFile(root / "equipment.js", R"JS(
            let events = 0;
            const stop = require('inventory').watchEquipment('armor', () => { ++events; }, 250);
            setTimeout(stop, 40);
            setTimeout(() => {
                if (events !== 0) throw Error('stopped equipment watcher delivered in-flight result');
                console.log('equipment in-flight stopped');
            }, 400);
        )JS");
        delayed.install(watcherTicket, "equipment.js", root / "equipment.js");
        check(delayed.start("equipment.js"), "start delayed equipment watcher");
        const auto delayedEquipmentRun = finish(delayed, "equipment.js");
        check(delayedEquipmentRun["state"] == "finished" && delayedEquipmentRun["log"] == "equipment in-flight stopped" && samples == 1,
            "equipment stop suppresses an in-flight result");
        install("world.js", R"JS(
            (async () => {
                const world = await Game.world();
                if (!world.ready || world.worldId !== 'stable:v1:test|0') throw Error('world identity');
                const chests = await Game.chestMemory();
                if (!chests.ready || chests.hasMore || chests.args.join(',') !== 'requestChestMemoryPage,,0,4') throw Error('chest page defaults');
                if (JsBridge.requestChestMemoryPage('木',4096,1) !== '' || JsBridge.requestChestMemoryPage('木',0,5) !== '' ||
                    JsBridge.requestChestMemoryPage('😀'.repeat(51),0,1) !== '') throw Error('chest page limits');
                if (JsBridge.toggleChestMemory() !== null) throw Error('chest toggle return');
                const atlas = await Game.atlasTravel();
                if (!Game.featureEnabled("memoryAtlas").enabled) throw Error('atlas feature');
                if (!atlas.ready || !atlas.enabled || atlas.layer !== 10000 || atlas.layers[1] !== 3 ||
                    atlas.worldSession !== 7 || 'route' in atlas) throw Error('exploration journal');
                const effects = await require('player').effects();
                const perspective = await require('camera').perspective();
                const movement = await require('player').movementInput();
                const mount = await require('player').mount();
                const floating = await require('player').fishingFloat();
                const hud = await require('app').hudState();
                const mining = await require('player').miningState();
                const use = await require('player').itemUseState();
                const range = await require('player').interactionRange();
                const view = await require('player').view();
                const actions = require('actions');
                const aim = await actions.aim();
                const aimedEntity = await actions.aim({entityDetails: true});
                let rejectedAimOption = false;
                try { actions.aim({entityDetails: 'yes'}); } catch (error) { rejectedAimOption = error instanceof TypeError; }
                if (!rejectedAimOption || aim.sample.kind !== 'none' || aimedEntity.worldRevision !== '7' ||
                    aimedEntity.sample.entity !== null || aimedEntity.sample.entityDetails.nameTag !== 'Pig')
                    throw Error('aim query module');
                const liveInventory = await Game.inventory();
                if (!liveInventory.ready || liveInventory.items[0].count !== 64) throw Error('Game.inventory');
                const inventoryTicket = JsBridge.requestPlayerInventory();
                for (;;) {
                    const reply = JSON.parse(JsBridge.takeGameQueryResult(inventoryTicket));
                    if (reply.status === 'done') {
                        if (!reply.data.ready || reply.data.items[0].count !== 64 || reply.data.selectedSlot !== 2 ||
                            reply.data.worldRevision !== '7') throw Error('inventory result');
                        break;
                    }
                    if (reply.status !== 'pending') throw Error(reply.error || reply.status);
                    await new Promise(resolve => setTimeout(resolve, 10));
                }
                if (!effects.ready || effects.sample.effects[0].id !== 16 ||
                    !perspective.ready || perspective.sample.code !== 1 || !movement.ready ||
                    movement.sample.x !== 0.5 || !movement.sample.manualMovement ||
                    mount.sample.mount.identifier !== 'minecraft:pig' || floating.sample.state !== 'none') throw Error('player modules');
                if (hud.sample.state !== 'visible' || mining.sample.progress !== 0.5 || use.sample.state !== 'idle' ||
                    range.sample.range !== 5.5 || view.sample.pitch !== 1.5) throw Error('player query modules');
                const ticket = JsBridge.requestPlayerView();
                for (;;) {
                    const reply = JSON.parse(JsBridge.takeGameQueryResult(ticket));
                    if (reply.status === 'done') {
                        if (reply.data.sample.pitch !== 1.5 || reply.data.sample.yaw !== -20 ||
                            reply.data.worldRevision !== '7') throw Error('view result');
                        console.log('world and player view');
                        return;
                    }
                    if (reply.status !== 'pending') throw Error(reply.error || reply.status);
                    await new Promise(resolve => setTimeout(resolve, 10));
                }
            })();
        )JS");
        check(scripts.start("world.js"), "start shared world query script");
        const auto worldRun = finish(scripts, "world.js");
        check(worldRun["state"] == "finished" && worldRun["log"] == "world and player view",
            "installed script preserves Game.world Promise and player-view query tickets");
        check(scripts.remove("world.js"), "release completed world fixture slot");
        install("chest.js", R"JS(
            const pager = Game.chestPager;
            if (!Object.isFrozen(pager)) throw Error('mutable chest API');
            if (pager.status().session !== '91' || pager.pages().pageCount !== 1) throw Error('chest status');
            const page = pager.page(0, '91');
            if (!pager.window(0, '91').ready || !pager.inventory('91').ready) throw Error('chest reads');
            for (const method of ['take', 'put', 'moveInChest', 'moveInInventory']) {
                const task = pager[method](page, 0, 1, 2);
                if (task.ticket !== '93') throw Error('chest move receipt');
            }
            for (const action of [() => pager.take(page, page.capacity, 0, 1),
                () => pager.put(page, 36, 0, 1), () => pager.put(page, 0, page.capacity, 1),
                () => pager.moveInInventory(page, 36, 0, 1), () => pager.moveInChest(page, 0, 0, 1)]) {
                let rejected = false;
                try { action(); } catch (error) { rejected = error instanceof RangeError; }
                if (!rejected) throw Error('chest slot range');
            }
            if (pager.moveStatus('93').state !== 'complete' || pager.cancelMove('93').moved !== 2) throw Error('chest result');
            console.log('chest pager compatibility');
        )JS");
        check(scripts.start("chest.js"), "start legacy chest pager script");
        const Value chestRun = finish(scripts, "chest.js");
        check(chestRun["state"] == "finished" && chestRun["log"] == "chest pager compatibility" && retiredChestOwners == 1,
            "Legacy chest pager reads, moves and owner retirement");
        check(scripts.remove("chest.js"), "release completed chest fixture slot");
        install("actions-tools.js", R"JS(
            const actions = require('actions');
            const caps = actions.capabilities();
            if (!caps.ready || !caps.look || !caps.attack || !caps.interact) throw Error('action capabilities');
            const look = actions.look({yaw: 45, pitch: -15, frames: 2});
            if (look.ticket !== '51' || look.kind !== 'look' || look.state !== 'queued') throw Error('look submit');
            if (actions.move({forward: 1, strafe: -0.5, frames: 3}).kind !== 'move') throw Error('move submit');
            if (actions.jump({frames: 2}).kind !== 'jump') throw Error('jump submit');
            if (actions.mine({x: 1, y: 64, z: -17, face: 1, frames: 4}).kind !== 'mine') throw Error('mine submit');
            if (actions.place({x: 1, y: 64, z: -17, face: 1, click: [0.5, 0.5, 0.5], held: {slot: 0, networkId: 9}}).kind !== 'place') throw Error('place submit');
            if (actions.use({frames: 5}).kind !== 'use') throw Error('use submit');
            if (actions.attack({entity: {key: '42', worldRevision: '7'}, restoreView: true}).kind !== 'attack') throw Error('attack submit');
            if (actions.interact({x: 1, y: 64, z: -17, face: 2}).kind !== 'interact') throw Error('interact submit');
            if (actions.status('51').state !== 'applied' || actions.cancel('51').state !== 'cancelled') throw Error('action lifecycle');
            let rejected = 0;
            for (const bad of [
                () => actions.look({yaw: 0, pitch: 95}),
                () => actions.move({forward: 2}),
                () => actions.jump({frames: 25}),
                () => actions.place({x: 0, y: 64, z: 0, face: 6}),
                () => actions.attack({entity: {key: 42}}),
                () => require('inventory').rankTools({x: 1, y: 5000, z: 0})
            ]) {
                try { bad(); } catch (error) { if (error instanceof RangeError || error instanceof TypeError) ++rejected; }
            }
            if (rejected !== 6) throw Error('action validation ' + rejected);
            const ranked = require('inventory').rankTools({x: 1, y: 64, z: -17, worldRevision: '7'}, {includeBackpack: true});
            if (!ranked.ready || ranked.bestSlot !== 4 || ranked.candidates[0].id !== 'minecraft:diamond_pickaxe') throw Error('rankTools');
            console.log('actions and rankTools passed');
        )JS");
        check(scripts.start("actions-tools.js"), "start actions and rankTools script");
        const Value actionRun = finish(scripts, "actions-tools.js");
        check(actionRun["state"] == "finished" && actionRun["log"] == "actions and rankTools passed" &&
            submittedActions == 8 && retiredActionOwners == 1,
            "Player write actions, rankTools and owner retirement " + actionRun.dump());
        check(scripts.remove("actions-tools.js"), "release actions-tools fixture slot");
        environmentMode = 8;
        environmentReads = 0;
        install("more-events.js", R"JS(
            const events = require('events');
            const seen = new Map();
            const group1 = ['sound', 'fishingBite', 'attack', 'swing', 'jump'];
            const stops1 = group1.map(type => events.subscribe(type, event => {
                if (event.type !== type || event.sequence !== '1') throw Error('bad event ' + type);
                seen.set(type, event);
                if (seen.size === group1.length) {
                    for (const stop of stops1) stop();
                    const group2 = ['hurt', 'itemRelease'];
                    const stops2 = group2.map(t => events.subscribe(t, ev => {
                        if (ev.type !== t || ev.sequence !== '1') throw Error('bad event ' + t);
                        seen.set(t, ev);
                        if (seen.size === group1.length + group2.length) {
                            for (const s of stops2) s();
                            if (seen.get('sound').name !== 'mob.pig.say' || seen.get('hurt').damage !== 2 ||
                                seen.get('fishingBite').event !== 'bite' || seen.get('itemRelease').slot !== 2)
                                throw Error('event payload mismatch');
                            console.log('all 7 events passed');
                        }
                    }, 50));
                }
            }, 50));
        )JS");
        check(scripts.start("more-events.js"), "start all 7 new events script");
        const Value moreEventsRun = finish(scripts, "more-events.js");
        check(moreEventsRun["state"] == "finished" && moreEventsRun["log"] == "all 7 events passed",
            "All 7 new native event types " + moreEventsRun.dump());
        check(scripts.remove("more-events.js"), "release more-events fixture slot");
        check(scripts.start("hello.js"), "restart finished worker");
        finish(scripts, "hello.js");
        install("loop.js", "while(true){}");
        check(scripts.start("loop.js"), "start managed loop");
        check(!scripts.start("loop.js"), "duplicate worker");
        check(!scripts.remove("loop.js"), "remove active worker");
        check(scripts.stop("loop.js"), "stop managed loop");
        check(finish(scripts, "loop.js")["state"] == "stopped", "managed stop state");
        check(scripts.remove("loop.js"), "remove finished worker");
        auto ticket = stringField(scripts.beginImport().get(), "ticket");
        publishFile(root / "source.js", "\xe3\x80\x80");
        rejects([&] { scripts.install(ticket, "blank.js", root / "source.js"); }, "blank unicode source");
        check(stringField(scripts.status().get(), "importState") == "error", "import error releases task");
        ticket = stringField(scripts.beginImport().get(), "ticket");
        scripts.cancelImport(ticket);
        rejects([&] { scripts.install(ticket, "cancelled.js", root / "source.js"); }, "cancelled import");
        check(!fs::exists(root / "installed/cancelled.js"), "cancelled import unpublished");
        check(scripts.remove("hello.js"), "remove managed script");
        Scripts external(root / "external-installed", [] { return true; },
            [](const auto&, const auto*) { return object(); }, root / "sources");
        external.sources();
        publishFile(root / "sources/source.js", "console.log('source')");
        ticket = stringField(external.beginImport().get(), "ticket");
        external.installSource(ticket, "source.js");
        check(fs::exists(root / "external-installed/source.js"), "external source installed");
        check(cJSON_GetArraySize(cJSON_GetObjectItem(external.sources().get(), "files")) == 1, "external source listing");
        std::cout << "PASS " << checks << " script runtime and lifecycle checks\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
