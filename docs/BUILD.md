# 构建与验证

主程序是原生 C/C++ 和 WinUI 3，不依赖 .NET。目标为 x86-64 Windows GUI。预装运行时是 [Microsoft Windows App SDK](https://learn.microsoft.com/windows/apps/windows-app-sdk/downloads) 的 x64 Windows App Runtime 1.8；不随主程序复制它的安装包。

## 原工程构建入口

在仓库根目录运行 `python3 build.py`。原脚本面向 Linux x64 交叉编译，要求 Python 3、curl、g++ 和 Zig；脚本标注的版本是 Zig 0.14.1。源码投影生成器、WinMD 和 NuGet 包版本写在脚本中。使用 `ZIG` 指定编译器，`WINRT_HEADERS` 可指向预生成头文件的父目录（需含 `winrt/`，包括 WinUI 与 Microsoft.UI.Interop.h）。默认缓存目录为 `.build/`，输出为 `out/TaskbarMonitor.exe`。构建会覆盖此输出，建议在副本中构建，不要直接在正在使用的目录尝试。

上游后续本机 Windows 构建记录使用 Zig 0.17.1、预生成 WinRT 投影和 Windows App SDK 1.8 的 Interop 头文件。工具链和投影并未打包；不同工具链的二进制不保证字节相同。此次整理没有另行冷启动构建，原版 EXE 是直接比对在用安装副本后归档的。

## 验证的含义

- `python -B tests/verify_exe.py out/TaskbarMonitor.exe`：只读解析 PE，校验 x64 GUI、清单、应用图标、驱动资源与哈希、启动标记；不会执行监控、清理内存或加载驱动。此项已在本次归档实跑。
- `python3 tests/run.py`：原项目的本机 C++ 逻辑与模拟状态测试入口，需能通过 `g++` 编译并执行本机测试程序；需先有相应输出文件。它不是 Windows 登录触发和物理 CPU 温度验收。本次归档未声称重跑了全部测试。
- 发布物 SHA-256 与 Windows 安装目录的在用文件完全相同。未为了整理归档启动应用、重新启动电脑、改动启动项、读取个人流量记录或执行清内存。
- `tests/local_test.cpp` 的两条路径改成无机器身份的虚构路径；`tests/startup_choices.py` 的 Zig 和缓存改为环境变量/项目相对路径。应用源码和资源均未改。
