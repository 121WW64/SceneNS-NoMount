# SceneNS NoMount

当前版本：**v3.1.18**

SceneNS 私有挂载隔离 —— KernelSU 模块。

这是一个面向 **KernelSU / SukiSU** 的模块，提供：

- NoMount VFS 路径重定向；
- Scene root shell 集成；
- Scene 调度相关路径补齐；
- 玻璃拟态 WebUI；
- 桌面背景；
- 开机自动拉起 Scene；
- 当前前台包名输出（原生 Binder 守护进程）。

模块不修改原始 system 分区，不创建 overlay/loop/bind mount，不新增 SELinux 策略。

> **必须配合 SceneNS Foreground Relay v1.11.0+ 使用。** 本模块负责采集前台包名并写入 Scene 私有目录，LSPosed 软件负责把前台信息注入 Scene。只安装其中任意一个都无法得到完整的 SceneNS 前台转接能力。

## 检测记录

模块项目保留了 4 项历史检测记录：

| Luna | Maple 日常检测 |
|---|---|
| <img src="docs/images/luna-check.jpg" width="360"> | <img src="docs/images/maple-daily.jpg" width="360"> |

| Maple 游戏检测 | 春秋 Native Check |
|---|---|
| <img src="docs/images/maple-game.jpg" width="360"> | <img src="docs/images/chunqiu-native.jpg" width="360"> |

这些记录属于本项目模块环境；不同 ROM、内核和 NoMount/SUSFS 配置下结果可能不同。

## 依赖

- KernelSU / SukiSU；
- **NoMount v2.3.1+**（自 SceneNS v2.0.0 起）；
- **SceneNS Foreground Relay v1.11.0+**（LSPosed 软件，前台注入与设置页）；
- SUSFS 可选，用于增强路径隐藏。

## 模块结构

```text
module/
├── module.prop
├── service.sh
├── post-fs-data.sh
├── rules.conf
├── bin/scene-ns
├── bin/scene-fg          # 原生 Binder 前台守护进程（v3.1.18+）
└── webroot/
    ├── index.html
    ├── style.css
    └── app.js
scene-fg/scene-fg.c       # 守护进程源码
```

## 配置同步

SceneNS Foreground Relay 的设置保存在自己的应用数据：

```text
/data/user/0/com.scenens.foreground/shared_prefs/scenens.xml
```

本模块以 root 读取该文件，并同步到 **Scene 私有目录**（不再写入 `/data/local/tmp`）：

```text
/data/user/0/com.omarea.vtools/files/scenens_interval
/data/user/0/com.omarea.vtools/files/scenens_fake_accessibility
/data/user/0/com.omarea.vtools/files/scenens_screen_on
```

这些文件属主为 Scene UID、权限 `0600`、SELinux 上下文与 Scene 私有目录一致。因此软件保存设置时不需要 root。模块是必需依赖。

同时把当前模块/前台/Scene 进程状态写入 Relay 应用私有目录：

```text
/data/user/0/com.scenens.foreground/files/relay_status
```

内容包含 `v/ts/fg/scene/pid/data/mod`（`data` 为模块数据目录，`mod` 为模块版本）。设置页据此显示“依赖模块已连接 / 未检测到模块”，并提供模块守护进程重启与诊断信息查看。

## 功能

### NoMount VFS

模块只注册 NoMount 路径规则，不创建挂载点：

```text
/dev/cpuset/top-app/sf
/proc/oplus_scheduler/sched_assist/sched_assist_enabled
/sys/module/perfmgr/parameters/perfmgr_enable
```

规则由 `service.sh` 在开机后应用。

### Scene root shell

模块维护：

```text
/data/adb/systemrw/scene-ns
```

并生成：

```text
/data/user/0/com.omarea.vtools/files/scene-su
```

### WebUI

模块包含 `module/webroot/`：

- 启动状态大卡片；
- 当前调度参数；
- 主页 / 设置；
- 使用桌面背景；
- 开机自动拉起 Scene；
- 长按设置延迟，默认 5 秒；
- 配置保存到 `/data/adb/systemrw/webui.conf`。

### 前台包名输出（v3.1.18 原生 Binder）

`bin/scene-fg` 是常驻的静态 C 守护进程，直接打开 `/dev/binder` 调用系统服务：

- `IActivityTaskManager.getTopVisibleActivity()`（binder 事务 `0x56`）获取当前前台/桌面包名；
- `IPowerManager.isInteractive()`（binder 事务 `0x11`）检测亮屏状态。

它不运行 shell 脚本，不执行 `dumpsys`，不创建子进程轮询；进程名在中性化后显示为内核工作线程样式。采样周期与 Relay 设置一致（默认 0.5 秒，范围 0.1–3600 秒）。

输出（归属 Scene UID、权限 `0600`、目录 SELinux 上下文一致）：

```text
/data/user/0/com.omarea.vtools/files/foreground
/data/user/0/com.omarea.vtools/files/foreground_rev
```

桌面包名也是合法前台，不会被跳过。

亮屏（`isInteractive` 0→1）时守护进程写入新的 `scenens_screen_on` 与 `foreground_rev`；若 Scene 进程不存在，后台执行 `EditorFileService` 唤醒，1 秒后仍未起来时用 `SceneFreezeProvider` 兜底。这里刻意不手工启动 `AccessibilitySceneMode`：手工 `start-service` 的辅助服务没有经过系统绑定，`onServiceConnected` 不会执行，Scene 会在亮屏时误报“辅助服务已失效，请重新激活辅助服务！”。Relay 会按亮屏标记让 Scene 恢复悬浮窗。

升级说明：v3.1.18 启动时会清理旧版 `foreground-watch.sh`/watchdog 进程以及 `/data/local/tmp/scenens_*` 文件；`foreground-watch.sh` 已从模块中移除。

## 构建

```sh
# 构建前台守护进程（需要 aarch64-linux-gnu-gcc）
sh scene-fg/build.sh
# 打包模块
./build.sh
```

输出：

```text
SceneNS-v3.1.18.zip
```

## 安装

1. 安装 NoMount v2.3.1+；
2. 刷入 `SceneNS-v3.1.18.zip`；
3. 重启。

## 回滚

```sh
ksud module uninstall scene_ns
rm -rf /data/adb/systemrw
rm -f /data/user/0/com.omarea.vtools/files/foreground
rm -f /data/user/0/com.omarea.vtools/files/foreground_rev
reboot
```

## 说明

- 不修改 Scene APK；
- 不修改原始 system 分区；
- 不新增 SELinux 策略；
- 不向 `/data/local/tmp` 写入运行时文件。
