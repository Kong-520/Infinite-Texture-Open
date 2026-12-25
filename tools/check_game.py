"""Exercise production ABI resolution with mapped ARM64 instruction fixtures."""
from host_env import BUILD, ROOT, run, wsl_path
from check_building_execution import main as check_building_execution
from check_rust import ensure_rust_host_lib, rust_include_flag


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    rust_lib = ensure_rust_host_lib()
    source = wsl_path(ROOT / "app/src/main/cpp")
    open_cpp = wsl_path(ROOT / "editions/open/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + open_cpp, "-I" + source + "/third_party/cjson", rust_include_flag(),
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/game-cjson.o", *includes)
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-g", "-O1", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/game_signatures.cpp"), source + "/game/Image.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        "-l:libcrypto.so.3", "-o", build + "/game-test")
    print(run(build + "/game-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/chest_memory.cpp"), source + "/services/ChestMemory.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        rust_lib, "-l:libcrypto.so.3", "-pthread", "-ldl", "-lm", "-o", build + "/chest-memory-test")
    print(run(build + "/chest-memory-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-ffunction-sections", "-fdata-sections", *includes,
        "-I" + wsl_path(ROOT / "tools/tests/stubs"),
        wsl_path(ROOT / "tools/tests/item_info_hud.cpp"), source + "/game/ItemInfoHud.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        "-Wl,--gc-sections", "-l:libcrypto.so.3", "-o", build + "/item-info-hud-test")
    print(run(build + "/item-info-hud-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-ffunction-sections", "-fdata-sections", *includes,
        "-I" + wsl_path(ROOT / "tools/tests/stubs"),
        wsl_path(ROOT / "tools/tests/subtle_effects.cpp"), source + "/game/SubtleEffects.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        "-Wl,--gc-sections", "-l:libcrypto.so.3", "-o", build + "/subtle-effects-test")
    print(run(build + "/subtle-effects-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-ffunction-sections", "-fdata-sections", *includes,
        "-I" + wsl_path(ROOT / "tools/tests/stubs"),
        wsl_path(ROOT / "tools/tests/hit_effect.cpp"), source + "/game/HitEffect.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        "-Wl,--gc-sections", "-l:libcrypto.so.3", "-o", build + "/hit-effect-test")
    print(run(build + "/hit-effect-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        "-I" + wsl_path(ROOT / "tools/tests/stubs"),
        wsl_path(ROOT / "tools/tests/game_update.cpp"), source + "/game/GameUpdate.cpp",
        source + "/game/Image.cpp", source + "/game/HookManager.cpp", source + "/core/Json.cpp",
        source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o", "-l:libcrypto.so.3",
        "-o", build + "/game-update-test")
    print(run(build + "/game-update-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        "-I" + wsl_path(ROOT / "tools/tests/stubs"),
        wsl_path(ROOT / "tools/tests/xray.cpp"), source + "/game/Xray.cpp", source + "/services/OreOutline.cpp",
        source + "/services/GlowWireframe.cpp", source + "/game/Image.cpp",
        source + "/game/HookManager.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp",
        build + "/game-cjson.o", "-l:libcrypto.so.3", "-o", build + "/xray-test")
    print(run(build + "/xray-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/pack_order.cpp"), source + "/game/PackOrder.cpp",
        "-o", build + "/pack-order-test")
    print(run(build + "/pack-order-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-ffunction-sections", "-fdata-sections", *includes,
        wsl_path(ROOT / "tools/tests/world_session.cpp"), source + "/game/WorldSession.cpp",
        source + "/game/GameClient.cpp", source + "/platform/crypto/Crypto.cpp",
        source + "/core/Json.cpp", "-Wl,--gc-sections", build + "/game-cjson.o",
        "-l:libcrypto.so.3", "-o", build + "/world-session-test")
    print(run(build + "/world-session-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-ffunction-sections", "-fdata-sections", *includes,
        "-I" + wsl_path(ROOT / "tools/tests/stubs"),
        wsl_path(ROOT / "tools/tests/resource_reload.cpp"), source + "/game/WorldRender.cpp",
        source + "/game/ResourceReload.cpp", source + "/game/ResourceReloadHooks.cpp",
        source + "/game/PackOrder.cpp",
        source + "/game/GameClient.cpp", source + "/game/WorldSession.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        "-Wl,--gc-sections", "-l:libcrypto.so.3", "-o", build + "/resource-reload-test")
    print(run(build + "/resource-reload-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/player_observation.cpp"), source + "/game/PlayerObservation.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        "-l:libcrypto.so.3", "-o", build + "/player-observation-test")
    print(run(build + "/player-observation-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/inventory_reader.cpp"), source + "/game/InventoryReader.cpp",
        source + "/game/InventoryHeldStack.cpp",
        source + "/game/InventoryMining.cpp",
        source + "/game/InventoryFarming.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        rust_lib, "-l:libcrypto.so.3", "-pthread", "-ldl", "-lm", "-o", build + "/inventory-reader-test")
    print(run(build + "/inventory-reader-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        "-I" + wsl_path(ROOT / "tools/tests/stubs"),
        wsl_path(ROOT / "tools/tests/inventory_selection.cpp"), source + "/game/InventorySelection.cpp",
        source + "/game/HookManager.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        rust_lib, "-l:libcrypto.so.3", "-pthread", "-ldl", "-lm", "-o", build + "/inventory-selection-test")
    print(run(build + "/inventory-selection-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-pthread", *includes,
        wsl_path(ROOT / "tools/tests/inventory_transactions.cpp"), source + "/services/InventoryTransactions.cpp",
        "-o", build + "/inventory-transactions-test")
    print(run(build + "/inventory-transactions-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/item_stack_response.cpp"), source + "/platform/net/ItemStackResponse.cpp",
        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
        source + "/game/InventoryTransactionPort.cpp", source + "/game/InventoryContainerTransfer.cpp",
        source + "/game/NativeInventoryRequest.cpp",
        source + "/services/InventoryTransactions.cpp", source + "/services/InventoryWindow.cpp",
        source + "/platform/net/InventoryWindowMessages.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp",
        build + "/game-cjson.o", rust_lib, "-l:libcrypto.so.3", "-pthread", "-ldl", "-lm",
        "-I" + wsl_path(ROOT / "tools/tests/stubs"),
        "-o", build + "/item-stack-response-test")
    print(run(build + "/item-stack-response-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        "-I" + wsl_path(ROOT / "tools/tests/stubs"), "-ffunction-sections", "-fdata-sections",
        "-Wl,--gc-sections", wsl_path(ROOT / "tools/tests/native_inventory_request.cpp"),
        source + "/game/NativeInventoryRequest.cpp", source + "/services/InventoryTransactions.cpp",
        "-o", build + "/native-inventory-request-test")
    print(run(build + "/native-inventory-request-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-pthread", *includes,
        wsl_path(ROOT / "tools/tests/player_actions.cpp"), source + "/services/PlayerActions.cpp",
        "-o", build + "/player-actions-test")
    print(run(build + "/player-actions-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/auto_fishing.cpp"), source + "/services/AutoFishing.cpp",
        "-o", build + "/auto-fishing-test")
    print(run(build + "/auto-fishing-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/trajectory.cpp"), source + "/services/Trajectory.cpp",
        source + "/render/TrajectoryGeometry.cpp", "-o", build + "/trajectory-test")
    print(run(build + "/trajectory-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/player_environment.cpp"), source + "/game/PlayerEnvironment.cpp",
        source + "/game/PlayerEnvironmentAim.cpp", source + "/game/PlayerEnvironmentQueries.cpp",
        source + "/game/EntityObservation.cpp", source + "/game/AtlasSurvey.cpp",
        source + "/game/BlockStates.cpp", source + "/game/BlockEntities.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        "-l:libcrypto.so.3", "-o", build + "/player-environment-test")
    print(run(build + "/player-environment-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/block_entities.cpp"), source + "/core/Json.cpp",
        source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        "-l:libcrypto.so.3", "-o", build + "/block-entities-test")
    print(run(build + "/block-entities-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/chunk_grid.cpp"), source + "/services/ChunkGrid.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        "-l:libcrypto.so.3", "-o", build + "/chunk-grid-test")
    print(run(build + "/chunk-grid-test").strip() + ", ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/sound_history.cpp"), source + "/services/SoundHistory.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        "-l:libcrypto.so.3", "-o", build + "/sound-history-test")
    run(build + "/sound-history-test")
    print("PASS sound classification, labels, coalescing, direction and reset checks, ASan and UBSan")
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        "-I" + wsl_path(ROOT / "tools/tests/stubs"),
        wsl_path(ROOT / "tools/tests/camera_snapshot.cpp"), source + "/game/CameraSnapshot.cpp",
        source + "/game/HookManager.cpp", source + "/core/Json.cpp",
        source + "/platform/crypto/Crypto.cpp", build + "/game-cjson.o",
        "-l:libcrypto.so.3", "-o", build + "/camera-snapshot-test")
    print(run(build + "/camera-snapshot-test").strip() + ", ASan and UBSan")
    check_building_execution()


if __name__ == "__main__":
    main()
