# 构建与验证

目标是 Windows x64 GUI 原生 C/C++、WinUI 3，依赖 [Windows App SDK](https://learn.microsoft.com/windows/apps/windows-app-sdk/downloads) 的 x64 Windows App Runtime 1.8，不需要 .NET 应用运行时。原构建脚本面向 Linux x64 交叉编译，使用 Python 3、curl、g++ 与 Zig（脚本原标注 Zig 0.14.1）。CPPWinRT / WinMD 与 NuGet 依赖均固定版本及哈希；`ZIG` 允许指定编译器，`WINRT_HEADERS` 指向既有投影头。运行 `python3 build.py`，在工作副本中生成 `.build/` 和 `out/TaskbarMonitor.exe`，不要直接在正在运行的安装目录构建。

1.0.1 的正式归档文件是本机当时实际构建并运行的 EXE，不是此次重新编译。因此，不能保证另一环境重建的字节完全相同。图标原始文件与构建所用压缩图标一起保存；HAWK.sys 固定为资源中已有上游签名版本。

- `python -B tests/verify_exe.py out/TaskbarMonitor.exe` 校验 x64 PE、应用/清理清单、完整图标帧、嵌入驱动与 SHA-256。不会运行应用、驱动、内存清理或改变 Windows 服务/计划任务。
- `python3 tests/run.py` 使用 g++ 编译并执行核心逻辑模拟测试，需要原脚本的构建环境；模拟通过不代表真实启动或测温一定成功。
- [1.0.1 验收与限制](VERIFICATION-1.0.1.md) 区分历史实际测温、模拟测试及本次静态复验。本次归档未重启/重新登录，也未替换正在工作的应用或测试驱动加载。

源代码、构建脚本、资源、测试、第三方声明及许可证均随此标签保存；使用编译产物进行分发须遵守随附许可证，GPLv3 衍生清理模块的对应源码位于 `src/cleaner/`。

仅两个测试文件的本机绝对路径恢复为 1.0.0 公开版本的便携测试路径/环境变量；生产 src 与 resources 字节不变。
