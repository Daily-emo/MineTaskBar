# 第三方来源与许可

本文件记录本地归档中实际包含的代码或资源，并将仅供比较的项目分开标注。归档并不更改任何上游版权或为第三方再授权。

| 组成 | 来源与处理 |
| --- | --- |
| RamCleaner、Mem Reduct、routine | [Daily-emo/RamCleaner](https://github.com/Daily-emo/RamCleaner)、[Mem Reduct v3.5.2](https://github.com/henrypp/memreduct/releases/tag/v.3.5.2)、[routine 固定提交](https://github.com/henrypp/routine/tree/5c3d2844547c414e7b5c03d8d49af383289b9f15)。程序直接链接相应 C 代码，而不是调用另一个 EXE。保留了 [改动说明](src/cleaner/NOTICE.md) 与两份原始 GPLv3 文本。在向他人提供组合程序前，应核对 GPLv3 关于整个组合作品、对应源码和构建材料的义务，不应只附第三方名称。 |
| HAWK.sys / BlackSharp.Driver | [上游固定源码与二进制](https://github.com/Blacktempel/BlackSharp.Driver/tree/3d23b84f87d707c0f6d02f9e5652c80922221cb0)。176,840 字节，Git blob `2c522e0c1888041580a03728c900fbeaa850564d`，与上游 `HAWK/SignedDriver/HAWK.sys` 字节匹配。作者 Blacktempel (Florian K.)；[Mozilla Public License 2.0](LICENSES/HAWK-MPL-2.0.txt)。保留上游版权和源代码访问方式，程序自行实现 C++ 前端；微软硬件发布者签名不等于对整个应用的背书。 |
| C++/WinRT、WinMD、Windows App SDK | 构建脚本使用 [C++/WinRT](https://github.com/microsoft/cppwinrt/tree/de3af5715a9c7bf7a188aa16d949888bd2bf72d1)、[WinMD](https://github.com/microsoft/winmd/tree/e3b05fe93b8cb69147f35f0e3610480f65e3ddf6) 生成投影。相关许可证见 [CppWinRT](LICENSES/CppWinRT.txt) 和 [WinMD](LICENSES/WinMD.txt)。Windows App SDK / NuGet 组件仍依各自许可；仓库未收录 Microsoft 的运行时安装包或工具缓存。 |
| TrafficMonitor / LibreHardwareMonitor | 任务栏布局、历史视图与取样口径参考 [TrafficMonitor V1.86](https://github.com/zhongyang219/TrafficMonitor/tree/V1.86)；CPU 取样源码说明兼容 [LibreHardwareMonitor 0.9.4 对应提交](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/tree/b8077435b898d57539956388cddf49f7dacb86f7)。未打包它们的 EXE/DLL。TrafficMonitor 本身采用 [Anti-996 v1.0](LICENSES/TrafficMonitor-Anti-996.txt)（[中文原文](LICENSES/TrafficMonitor-Anti-996.zh-CN.txt)），不是 MIT。参考其功能不等同于结论性确认每一行的来源；若另行公开分发，应区分参考行为与直接改编代码的授权。 |
| 图标 | 保留项目现有图标及无损处理版本。此处不单独授予第三方图形商标或插画许可。 |

作为本机版本的来源登记，并非重新授权或承诺可在任意场景公开分发。
