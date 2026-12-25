cmake_minimum_required(VERSION 3.22.1)
project(infinite_texture LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(INFINITE_EDITION_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../../editions/open"
    CACHE PATH "Directory containing edition.cmake and edition C++ sources")
if(NOT EXISTS "${INFINITE_EDITION_DIR}/edition.cmake")
    message(FATAL_ERROR "Missing edition.cmake at ${INFINITE_EDITION_DIR}")
endif()

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../../third_party/xcrash/cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/xcrash")

set(DOBBY_GENERATE_SHARED OFF CACHE BOOL "" FORCE)
set(DOBBY_DEBUG OFF CACHE BOOL "" FORCE)
set(Plugin.SymbolResolver OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../../third_party/dobby"
    "${CMAKE_CURRENT_BINARY_DIR}/dobby")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../../third_party/brotli"
    "${CMAKE_CURRENT_BINARY_DIR}/brotli")

add_library(ssl STATIC IMPORTED)
set_target_properties(ssl PROPERTIES IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/third_party/openssl/lib/libssl.a")
add_library(crypto STATIC IMPORTED)
set_target_properties(crypto PROPERTIES IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/third_party/openssl/lib/libcrypto.a")

add_library(quickjs STATIC
    third_party/quickjs/quickjs.c
    third_party/quickjs/cutils.c
    third_party/quickjs/dtoa.c
    third_party/quickjs/libregexp.c
    third_party/quickjs/libunicode.c
)
set_target_properties(quickjs PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(quickjs PRIVATE _GNU_SOURCE CONFIG_VERSION="2026-06-04")
target_compile_options(quickjs PRIVATE -Os -fvisibility=hidden -ffunction-sections -fdata-sections)

set(RUST_CRATE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../rust/infinite_rust")
set(RUST_TARGET_DIR "${CMAKE_CURRENT_BINARY_DIR}/rust-target")
set(RUST_TARGET_TRIPLE "aarch64-linux-android")
set(RUST_STATIC_LIB "${RUST_TARGET_DIR}/${RUST_TARGET_TRIPLE}/release/libinfinite_rust.a")
find_program(CARGO_EXECUTABLE cargo HINTS "$ENV{USERPROFILE}/.cargo/bin" "$ENV{HOME}/.cargo/bin" REQUIRED)
get_filename_component(CARGO_BIN_DIR "${CARGO_EXECUTABLE}" DIRECTORY)
find_program(RUSTC_EXECUTABLE rustc HINTS "${CARGO_BIN_DIR}" REQUIRED)
file(GLOB_RECURSE RUST_SOURCES CONFIGURE_DEPENDS "${RUST_CRATE_DIR}/src/*.rs" "${RUST_CRATE_DIR}/Cargo.toml")
add_custom_command(
    OUTPUT "${RUST_STATIC_LIB}"
    COMMAND "${CMAKE_COMMAND}" -E env
        "RUSTC=${RUSTC_EXECUTABLE}"
        "CARGO_TARGET_DIR=${RUST_TARGET_DIR}"
        "CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER=${CMAKE_C_COMPILER}"
        "CARGO_TARGET_AARCH64_LINUX_ANDROID_AR=${CMAKE_AR}"
        "RUSTFLAGS=-C relocation-model=pic"
        "${CARGO_EXECUTABLE}" build --manifest-path "${RUST_CRATE_DIR}/Cargo.toml" --release --target "${RUST_TARGET_TRIPLE}"
    DEPENDS ${RUST_SOURCES}
    COMMENT "Building Rust memory-safe core staticlib (${RUST_TARGET_TRIPLE})"
    VERBATIM
)
add_custom_target(infinite_rust_build DEPENDS "${RUST_STATIC_LIB}")
add_library(infinite_rust STATIC IMPORTED)
set_target_properties(infinite_rust PROPERTIES IMPORTED_LOCATION "${RUST_STATIC_LIB}")
add_dependencies(infinite_rust infinite_rust_build)

add_library(weibosdkcore SHARED
    core/Jni.cpp
    core/Json.cpp
    building/PixelArt.cpp
    building/PixelArtControl.cpp
    building/Document.cpp
    building/BlockMapper.cpp
    building/BlockMapperJava.cpp
    building/BlockMapperNative.cpp
    building/BlockTransform.cpp
    building/Materials.cpp
    building/CommandFormatter.cpp
    building/ConstructionPlan.cpp
    building/CommandMusic.cpp
    building/ChunkedBlueprint.cpp
    building/ChunkedBlueprintBuilder.cpp
    building/ChunkedProjection.cpp
    building/ChunkedProjectionMesh.cpp
    building/StreamingImport.cpp
    building/Projection.cpp
    building/ProjectionShapes.cpp
    building/ProjectionTargets.cpp
    game/BuildingFeature.cpp
    game/BuildingMaterials.cpp
    game/BuildingPrinter.cpp
    game/BuildingWorldExport.cpp
    game/BuildingMusic.cpp
    game/BuildingProjection.cpp
    game/BuildingExecution.cpp
    game/BuildingMapMaker.cpp
    game/BuildingMapAnvil.cpp
    game/BuildingCommandWriter.cpp
    game/BuildingUndo.cpp
    game/BuildingScript.cpp
    formats/Schematic.cpp
    formats/IBuild.cpp
    formats/IBuildConvert.cpp
    formats/RawNbt.cpp
    formats/Bdx.cpp
    formats/Brotli.cpp
    formats/Infinity.cpp
    formats/Litematic.cpp
    formats/Midi.cpp
    formats/StreamIo.cpp
    formats/StreamingSchematic.cpp
    formats/StreamingLitematic.cpp
    formats/StreamingBinary.cpp
    formats/StreamingWriters.cpp
    game/FeatureRegistry.cpp
    game/ScriptPlayerActions.cpp
    game/EntityOutline.cpp
    game/ActorModelCapture.cpp
    game/ItemInfoHud.cpp
    game/SubtleEffects.cpp
    game/HitEffect.cpp
    game/DeathDissolveFeature.cpp
    game/WeaponTrailFeature.cpp
    game/SoundEventObserver.cpp
    game/SoundFeatures.cpp
    game/BarrelRollFeature.cpp
    game/DynamicLightFeature.cpp
    game/FreeCamFeature.cpp
    game/PlayerRenderFeature.cpp
    game/ToolGlowFeature.cpp
    game/RenderAppearanceFeature.cpp
    game/ItemRenderAnimationFeature.cpp
    game/ItemRenderAnimation.cpp
    game/MovementTrail.cpp
    game/CameraMotionBlur.cpp
    game/WeatherEnhancement.cpp
    game/UnderwaterCaustics.cpp
    game/EnvironmentVisualFeatures.cpp
    game/FeatureRuntime.cpp
    core/Runtime.cpp
    core/RuntimeControl.cpp
    core/RuntimeQueries.cpp
    services/ScriptQueries.cpp
    services/InventorySnapshot.cpp
    services/InventoryTransactions.cpp
    services/BuildingCommands.cpp
    services/BuildingExecutionStore.cpp
    services/ProjectionPrinter.cpp
    services/MusicPlayback.cpp
    services/DeathDissolve.cpp
    services/DeathDissolveMesh.cpp
    services/WeaponTrail.cpp
    services/InventoryWindow.cpp
    services/HotbarRefill.cpp
    services/ToolSelection.cpp
    services/Farming.cpp
    services/EventHistory.cpp
    services/SoundHistory.cpp
    services/SpatialAudio.cpp
    services/BarrelRoll.cpp
    services/DynamicLight.cpp
    services/FreeCam.cpp
    services/PlayerRender.cpp
    services/ToolGlow.cpp
    services/RenderAppearance.cpp
    services/RenderMatrix.cpp
    services/PlayerActions.cpp
    services/AutoFishing.cpp
    services/Trajectory.cpp
    services/DisplayNames.cpp
    services/Crafting.cpp
    services/CraftingPlan.cpp
    services/BlockQueries.cpp
    services/StructureSearch.cpp
    services/ChunkGrid.cpp
    services/OreOutline.cpp
    services/ContainerEsp.cpp
    services/HeartTrail.cpp
    services/GlowWireframe.cpp
    render/WorldBatch.cpp
    render/WorldGlow.cpp
    render/ModelOutline.cpp
    render/PlayerRenderPass.cpp
    render/NightSkyPass.cpp
    render/WeatherPass.cpp
    render/CausticsPass.cpp
    render/ToolOutline.cpp
    render/DeathDissolvePass.cpp
    render/ProjectionPass.cpp
    render/ScreenPostprocess.cpp
    services/ChestMemory.cpp
    services/ChestLocations.cpp
    services/Atlas.cpp
    services/AtlasStorage.cpp
    services/AtlasNotes.cpp
    services/AtlasClues.cpp
    services/AtlasScenery.cpp
    services/AtlasRaster.cpp
    services/AtlasRasterPalette.cpp
    script/Engine.cpp
    script/Storage.cpp
    script/Files.cpp
    script/Api.cpp
    script/Value.cpp
    script/Scripts.cpp
    script/Screen.cpp
    game/Image.cpp
    game/Signatures.cpp
    game/HookManager.cpp
    game/GameUpdate.cpp
    game/GameClient.cpp
    game/WorldRender.cpp
    game/WorldSession.cpp
    game/PackOrder.cpp
    game/ResourceStack.cpp
    game/ResourcePackControl.cpp
    game/ResourceReload.cpp
    game/ResourceReloadHooks.cpp
    game/ResourceSource.cpp
    game/Startup.cpp
    game/StartupProgress.cpp
    game/StartupProgressCocos.cpp
    game/Xray.cpp
    game/OreScan.cpp
    game/ContainerScan.cpp
    game/ContainerEspFeature.cpp
    game/NightVision.cpp
    game/PlayerObservation.cpp
    game/PlayerEnvironment.cpp
    game/PlayerEnvironmentAim.cpp
    game/PlayerEnvironmentQueries.cpp
    game/EntityObservation.cpp
    game/PlayerActionPort.cpp
    game/PlayerActionBlock.cpp
    game/PlayerActionEntity.cpp
    services/Breeding.cpp
    game/NativeBlockUse.cpp
    game/PlayerActionLook.cpp
    game/AutoFishingFeature.cpp
    game/TrajectoryFeature.cpp
    render/TrajectoryGeometry.cpp
    game/AtlasSurvey.cpp
    game/BlockStates.cpp
    game/BlockEntities.cpp
    game/CameraSnapshot.cpp
    game/NativeUiItemRenderer.cpp
    game/InventoryReader.cpp
    game/ContainerReader.cpp
    game/ContainerScenes.cpp
    services/ChestPlan.cpp
    services/ChestDiscovery.cpp
    game/ChestDiscovery.cpp
    game/InventoryChest.cpp
    game/ChestPagerFeature.cpp
    game/ChestPagerCommands.cpp
    game/ChestPagerScripts.cpp
    game/ChestPagerSearch.cpp
    game/ChestPagerTransfers.cpp
    game/ChestPagerVisits.cpp
    game/InventoryHeldStack.cpp
    game/InventorySelection.cpp
    game/InventoryTransactionPort.cpp
    game/InventoryContainerTransfer.cpp
    game/InventoryActions.cpp
    game/InventoryRuntime.cpp
    game/NativeHotbarSelection.cpp
    game/HotbarRefillFeature.cpp
    game/AutoToolFeature.cpp
    game/AutoFarmerFeature.cpp
    game/AutoFarmerWorld.cpp
    game/BreedingObservation.cpp
    game/AutoBreedFeature.cpp
    game/AutoBreedWorld.cpp
    game/MiningObservation.cpp
    game/InventoryMining.cpp
    game/InventoryFarming.cpp
    game/NativeInventoryRequest.cpp
    game/NativeBuildingRpc.cpp
    game/NativeCommandBlock.cpp
    platform/crypto/Crypto.cpp
    platform/net/Connection.cpp
    platform/net/HttpClient.cpp
    platform/net/ItemStackResponse.cpp
    platform/net/BuildingRpc.cpp
    platform/net/InventoryWindowMessages.cpp
    platform/net/WebSocket.cpp
    platform/web/WebDocuments.cpp
    platform/web/MusicCover.cpp
    platform/resource/Archive.cpp
    platform/resource/PackLibrary.cpp
    platform/resource/ResourceStore.cpp
    third_party/cjson/cJSON.c
)
include("${INFINITE_EDITION_DIR}/edition.cmake")
target_include_directories(weibosdkcore PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${INFINITE_EDITION_DIR}/cpp"
    "${RUST_CRATE_DIR}/include"
    third_party/cjson
    third_party
    third_party/openssl/include
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../../third_party/dobby/include"
)
target_compile_options(weibosdkcore PRIVATE -Os -ffunction-sections -fdata-sections -fvisibility=hidden
    "$<$<COMPILE_LANGUAGE:CXX>:-Wall>"
    "$<$<COMPILE_LANGUAGE:CXX>:-Wextra>"
    "$<$<COMPILE_LANGUAGE:CXX>:-Werror>"
)
target_link_options(weibosdkcore PRIVATE
    -Wl,--gc-sections
    -Wl,--exclude-libs,ALL
    -Wl,-z,max-page-size=16384
    "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/core/exports.map"
)
target_link_libraries(weibosdkcore PRIVATE infinite_rust quickjs dobby build_import_brotli_decoder build_import_brotli_encoder ssl crypto log dl z EGL GLESv3)
