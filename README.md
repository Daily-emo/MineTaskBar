# MineTaskBar 1.0.1

**Taskbar Monitor** 是一款 Windows x64 任务栏监视器。上传与下载速度、CPU 和内存占用、CPU 温度和频率都可以直接在任务栏查看。

[下载 TaskbarMonitor.exe](https://github.com/Daily-emo/MineTaskBar/releases/download/v1.0.1/TaskbarMonitor.exe) · [发布说明](https://github.com/Daily-emo/MineTaskBar/releases/tag/v1.0.1) · [SHA-256](docs/SHA256SUMS-1.0.1.txt) · [编译与测试](docs/BUILD.md)

## 开始使用

1. 确认已安装 [Windows App Runtime 1.8 x64](https://learn.microsoft.com/windows/apps/windows-app-sdk/downloads)。将 `TaskbarMonitor.exe` 放入本地固定磁盘的独立可信目录，保留原文件名。保存设置和更新需要该目录的写权限。
2. 打开程序。AMD 和 Intel 电脑均可使用网速、CPU 使用率、内存与流量统计。当前 CPU 测温仅支持具备 DTS 的 Intel 处理器，需要管理员权限。暂不支持 AMD CPU 测温。
3. 右键监视器打开“历史流量统计”“任务管理器”或“设置”。双击默认执行内存清理，可在设置中改为启动指定程序或快捷方式。

## 设置与更新

<p><img src="docs/about.png" width="490" alt="展开关于软件，图标和版本右侧为检查更新按钮"></p>

设置页最小内容宽度为 550 像素（100% 缩放）。可调整开机启动、双击操作、刷新间隔和 CPU 使用率来源。

展开“关于软件”，点击软件图标同一行右侧的“检查更新”。**有新版时会直接下载、验证并重启程序**，请在方便重启时操作。已经是最新版时，版本和作者所在的一行会短暂显示“已是最新版本”，然后恢复。检查和下载共用 5 秒联网时间，超时后可手动重试。

只有点击检查才会联网更新。启动、定时、退出和关机时均不会触发自动检查或安装。[更新和恢复方式](docs/UPDATE.md)

## CPU 温度与异常记录

<p><img src="docs/temperature.png" width="490" alt="86°C 时只将数字标红，温度异常记录展开后显示时间、峰值、最大温差和类型"></p>

有效读数**高于 85°C** 时，任务栏和设置页的温度数字会变红。降到 85°C 或更低时恢复正常颜色。温度栏始终优先显示读数。

“温度异常记录”默认折叠。点击该行可查看最近 5 条记录。单次有效峰值高于 80°C，或连续两次完整采样的核心温差均超过 20°C 时，分别记为高温或温差异常。一次连续异常只更新峰值与最大温差。

记录保存在 `TaskbarMonitor.ini` 的 `[TemperatureHistory]` 节，重启后仍可查看。历史流量文件 `history_traffic.dat` 只保存流量数据。

## 历史流量

<p>
  <img src="docs/history-list.png" width="48%" alt="历史流量列表和均衡比例条形图">
  <img src="docs/history-calendar.png" width="48%" alt="深色日历视图与每日流量">
</p>

列表按日、周、月、季度或年汇总。线性比例方便比较倍数，对数比例适合跨度很大的数据，均衡比例根据非零流量的中位数与峰值调整条长。切换比例不会改变原始数据或统计总量。日历视图可查看每日流量和月合计。以上截图使用隔离预览数据。

## 文件与权限

- 设置和流量历史保存在程序目录的 `TaskbarMonitor.ini` 和 `history_traffic.dat`。备份时请一并保留可能存在的 `.redo` 恢复文件。
- 仅在程序和父目录都受保护时启用管理员开机启动。请保持系统安全功能开启。
- 主程序未做 Authenticode 签名，内嵌的 HAWK 驱动具有独立签名。程序和校验值来自同一仓库，SHA-256 用于核对文件内容，不能独立证明发布者身份。

[界面](src/ui/) · [采样](src/sampling/) · [测温](src/temperature/) · [数据存储](src/storage/) · [更新模块](src/update/) · [测试](tests/)

程序包含从 GPLv3 项目衍生的[内存清理代码](src/cleaner/)。请参阅[第三方来源与许可](THIRD_PARTY_NOTICES.md)。
