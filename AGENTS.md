# GakuAudio

## 仓库与分支模型

- 单分支 `main` 仓库（`git-work/GakuAudio/main`）。
- 在验证所请求的改动后，于 `main` 上创建本地 Git 检查点；除非获得明确授权，否则不要推送到远程仓库。

## 构建与验证

- 使用 `build.ps1`（`-Target Runtime|Tests|All`）执行本地 MSVC/MSBuild 构建（`GakuAudio.vcxproj`）及测试运行。
- 使用 `tests/run_tests.ps1` 进行离线 C++ 验证（`test_gakuaudio.cpp`）。
- 运行 `powershell -NoProfile -ExecutionPolicy Bypass -File tools\check_contract_headers.ps1`（`tests/run_tests.ps1` 也会调用该脚本），以校验内置（vendored）`GakuLoader-API` 头文件（`GakuPlugin.h`、`GakuPluginMetadata.h`、`GakuPaths.h`、`GakuPaths.hpp`）与同级 `GakuLoader-API` / `GakuLoader` 检出目录的 SHA256 一致性。

## 契约与 ABI 稳定性

- 保持 `include/GakuAudio.h` 中 `gakuaudio.core/v1`（`GAKU_SERVICE_AUDIO_CORE`、`GAKU_AUDIO_VERSION`）的 C ABI 稳定性；不要破坏 v1 结构体现有的内存布局、字段偏移、枚举值或函数签名。

## 工程卫生与边界约束

- 所有 `.ps1` 脚本必须严格保持纯 ASCII 编码（兼容 Windows PowerShell 5.1 ANSI 解析）。
- 将本地交接与规划文档存放在 `DevAgents/handoffs/` 下（已通过 `DevAgents/` 在 Git 中忽略）。
- 除非获得授权，否则不要部署到任何游戏目录或推送到远程仓库。
