# Infinite Texture (Open Edition)

Infinite Texture 独立开源版（Android `arm64-v8a`，API 28–35，MIT License）。

## 架构概览

- **Kotlin (`app/src/main/kotlin`, `editions/open/kotlin`)**：Xposed 入口（`HookInit`）、本地启动台与资源包管理、游戏内悬浮层、WebView/JsBridge 及统一 `SettingsStore`。
- **C++20 核心 (`app/src/main/cpp`)**：唯一导出 JNI 入口（`JNI_OnLoad`）、统一 `Runtime` 控制面、`FeatureRegistry`、世界渲染管线、多格式建筑与分块投影、QuickJS 本地脚本引擎。
- **开源版扩展 (`editions/open/cpp`)**：本地会话、`ITOPEN01` AES-128-CBC 加密包解码（`OpenPackCipher`）与基于 `memfd_create` 的不落地资源读取（`ResourceRead`）。
- **Rust 安全解析核心 (`app/src/main/rust/infinite_rust`)**：纯 `std` 静态库，覆盖 ZIP/ZIP64、NBT/BDX/Schematic/Litematic/IBuild/Infinity/MIDI、二进制 RPC、背包协议与存储解析。

## 构建环境与命令

需准备 JDK 21、Android SDK 35、NDK 26.1.10909125、CMake 3.22.1 及 Rust（`aarch64-linux-android` 目标）。

```powershell
.\gradlew.bat :app:assembleRelease --console=plain
```

构建产物位于 `app/build/outputs/apk/release/app-release-unsigned.apk`（调试版可执行 `:app:assembleDebug`）。

## 本地不落地加密资源包 (`ITOPEN01`)

支持通过 `editions/open/tools/encrypt_pack.py` 将材质包或单文件加密为 `ITOPEN01`（AES-128-CBC），运行时在内存描述符中按需解密，明文不落盘：

```powershell
python editions/open/tools/encrypt_pack.py encrypt-pack <input_pack_dir> <output.zip>
python editions/open/tools/encrypt_pack.py encrypt-file <input_file> <output.bin>
python editions/open/tools/encrypt_pack.py decrypt-file <input.bin> <output_file>
```

## 主机验证

```powershell
python tools/check_architecture.py
python tools/check_rust.py
python tools/check_open_cipher.py
```

## 开源协议

本项目基于 [MIT License](LICENSE) 开源。

## 免责声明（Disclaimer）

1. **仅供学习与研究**：本项目为开源技术研究与本地功能扩展项目，不对游戏服务端进行攻击或篡改，也不旨在干扰其他正常玩家的游戏体验。
2. **本地进程影响**：本项目在运行期间使用了 Xposed 与 Native Hook 技术，会加载至目标游戏本地进程并修改部分本地函数调用与资源读取行为，可能引发进程不稳定、闪退、崩溃、画面或音频异常，或与游戏版本更新及其他模块产生兼容问题。
3. **规则与账号风险**：任何对客户端本地进程的挂钩或修改行为，均可能触发目标游戏的客户端完整性校验、反作弊策略或违反其用户协议（ToS / EULA），并存在功能受限或账号封禁的潜在风险。请使用者在充分了解上述风险的前提下，自行决定是否使用、测试或仅在合规的本地环境中研究。
4. **按“原样”提供与责任限制**：依据 [MIT License](LICENSE)，本软件按“原样”（AS-IS）提供，不附带任何明示或默示担保（包括但不限于适销性、特定用途适用性及不侵权担保）。在任何情况下，作者与贡献者均不对因使用、修改、分发或无法使用本软件及其衍生版本所导致的任何直接、间接、偶然或后果性损失（包括但不限于数据丢失、设备故障或账号损失）承担责任。
5. **合规与权利声明**：使用者应自行遵守所在地区的法律法规及相关平台规定；请勿将本项目用于任何违法、破坏服务安全或损害他人合法权益的用途。本项目与任何游戏厂商及其关联方无隶属、授权、认可或赞助关系，亦不包含或分发任何受版权保护的游戏本体资源。

继续编译、安装、运行或分发本项目即视为您已阅读并接受上述免责声明与 [MIT License](LICENSE) 条款。
