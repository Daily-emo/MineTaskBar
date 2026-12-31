# 构建与测试

MineTaskBar 1.0.2 的目标平台是 Windows x64。请在源码仓库根目录运行下列命令，这里应有 `build_windows.py`、`build.py`、`src/`、`resources/` 和 `tests/`。将日常使用的程序与构建目录分开，避免覆盖运行中的 EXE 和个人数据。

## Windows x64

需要 Python 3.10 或更高版本、Zig 0.17.1、C++/WinRT 投影及 Windows App SDK 1.8 的互操作头文件。Windows 构建脚本使用已安装的工具。运行主程序或 WinUI 预览还需要 Windows App Runtime 1.8 x64。

| 环境变量 | 目录内容 |
|---|---|
| `WINUI_TOOLS` | `zig-x86_64-windows-0.17.1/zig.exe` 及 `projection/winrt/Microsoft.UI.Xaml.h`。投影需包含 Windows 和 WinUI 3 类型。 |
| `WINUI_INTEROP` | Microsoft.WindowsAppSDK.InteractiveExperiences 1.8.260708001 的 `include` 目录，内含 `winrt/Microsoft.UI.Interop.h`。 |

下面是 PowerShell 示例，请按实际位置设置这两个变量。生成投影所需的元数据和步骤可参考 [build.py](../build.py) 中的 `project()`。

```powershell
$env:WINUI_TOOLS = 'C:\Tools\WinUI'
$env:WINUI_INTEROP = 'C:\Tools\WindowsAppSDK\include'
python -B -X utf8 .\build_windows.py --name candidate
python -B -X utf8 .\tests\verify_exe.py .\out\candidate\TaskbarMonitor.exe
Get-FileHash -Algorithm SHA256 -LiteralPath .\out\candidate\TaskbarMonitor.exe
```

默认目标为 `candidate`。编译器使用 C++20、C17 和 `-Oz`，默认对程序对象启用链接时优化。Windows 构建使用系统 LZMS 压缩内嵌的测温资源，保留源码中的原始驱动。

| 目标 | 输出及用途 |
|---|---|
| `--name candidate` | `out/candidate/`，平常开发和测试使用。 |
| `--name release` | `out/release/`，生成正式发布件与校验清单。 |
| `--name size` | `out/Build/size/image.exe`，用于比较体积，可配合 `--no-lto`。 |
| `--name test` | `out/Build/logic/`，运行离线回归测试。 |
| `--name counters` | 读取 Windows 实际性能计数器，检查 CPU 数据源切换。 |
| `--name preview` | `out/Build/preview/image.exe`，生成独立窗口预览程序。 |

候选和发布目录均包含 `TaskbarMonitor.exe`、`SHA256SUMS.txt` 和 `SHA256SUMS-1.0.2.txt`。编译缓存、中间文件和测试程序放在仓库内的 `out/Build/`。换用其他工具链或构建选项可能改变文件大小和摘要。

## 验证

先生成当前版本的候选或发布程序。测试会优先查找匹配当前三段版本的候选件。若同一版本重新编译过多次，请确认实际受测文件的 SHA-256。

```powershell
python -B -X utf8 .\build_windows.py --name test
python -B -X utf8 .\build_windows.py --name counters
```

离线测试使用模拟服务和临时数据。更新交接测试会在独立目录中启动不含驱动的测试程序，演练手动更新、重启、文件占用与失败回退。驱动资源验证只读载入 EXE 的资源，解压后与原件逐字节比对。测试不会安装下载件或替换日常程序。

如需联网比对 GitHub 的最新正式版，可运行以下命令。它会重跑测试并在内存中下载、校验公开发布件。使用计费网络时可跳过此项。

```powershell
python -B -X utf8 .\build_windows.py --name test --live
```

可运行 `.\out\Build\logic\update_github.exe --live-slow` 单独验证慢速下载。该诊断明确请求公开发布件，在版本查询成功后等待 5.5 秒，再读取同一版本的清单和 EXE，在内存中核对长度及摘要。日常应用只会为更高版本请求这些文件。

### WinUI 隔离预览

设置页检查覆盖 550 DIP 初始内容宽度、手动拉宽后自动调高、靠近工作区底边时向上展开、折叠卡片与窗口同步收起、折线图提示和按钮悬停区域。需要记录开合动画时，在启动预览前设置 `$env:MINE_CAPTURE_UPDATE = '1'`，预览会把窗口帧与时间戳写到 `out/Build/preview/`。

```powershell
python -B -X utf8 .\build_windows.py --name preview
$qa = (Resolve-Path .\out\Build\preview).Path
$proc = Start-Process -FilePath (Join-Path $qa 'image.exe') -WorkingDirectory $qa -WindowStyle Hidden -Wait -PassThru
$proc.ExitCode
Get-Content -LiteralPath (Join-Path $qa 'results.txt') -Tail 1
```

预览使用模拟流量、温度和更新状态，短暂显示测试窗口。它不含 HAWK 驱动资源，也不会启动真实更新。成功时退出码为 `0`，结果文件末行是 `failures=0`。

## Linux 交叉编译

交叉编译入口使用 Python 3.10+、Zig 0.14.1、curl 和支持 C++20 的 g++。可用 `ZIG` 指定编译器路径，或在 PATH 中提供 `zig`。设置 `WINRT_HEADERS` 可复用已有投影，目录中也要有 `winrt/Microsoft.UI.Interop.h`。缺少投影时，脚本会联网取得固定版本的依赖，可用 `MINE_BUILDER` 指定工具缓存根目录。

```sh
python3 -B build.py
python3 -B tests/run.py
```

交叉编译保留原始驱动资源，文件大小会与 Windows 构建不同。Linux 测试覆盖可移植逻辑、模拟场景和静态 PE 校验。WinUI、真实 Windows 进程交接和联网检查请在 Windows 上验证。本版使用 Windows 构建，未对 Linux 交叉编译进行同等复验。

[更新与发布清单](UPDATE.md) · [第三方来源与许可](../THIRD_PARTY_NOTICES.md)


## 版本一致性

当前源码版本为 `1.0.2`。[版本模型](../src/update/model.hpp)只包含主版本、次版本和修订号。[构建检查](../version_info.py)核对三段版本、资源脚本和应用清单。Windows 的数值文件版本和产品版本保留四个槽位，最后一项必须为零，程序界面、标签和更新比较均只使用前三项。

隔离测试覆盖手动检查、下载、校验、重启交接、失败回退、超时及多次点击。温度测试还覆盖 85°C 颜色边界、异常合并、INI 重启恢复与文件占用。隔离预览使用本地数据，不会启动联网更新。README 中的界面图片来自运行中的软件，测试预览图只放在构建目录。
