# SceneNS NoMount

当前版本：**v3.1.17**

SceneNS 私有挂载隔离 —— KernelSU 模块。

这是一个面向 **KernelSU / SukiSU** 的模块，提供：

- NoMount VFS 路径重定向；
- Scene root shell 集成；
- Scene 调度相关路径补齐；
- 玻璃拟态 WebUI；
- 桌面背景；
- 开机自动拉起 Scene；
- 当前前台包名输出。

模块不修改原始 system 分区，不创建 overlay/loop/bind mount，不新增 SELinux 策略。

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
- SUSFS 可选，用于增强路径隐藏。

## 模块结构

```text
module/
├── module.prop
├── service.sh
├── post-fs-data.sh
├── rules.conf
├── bin/scene-ns
└── webroot/
    ├── index.html
    ├── style.css
    └── app.js
```

## 配置同步

SceneNS Foreground Relay 的设置保存在自己的应用数据：

```text
/data/user/0/com.scenens.foreground/shared_prefs/scenens.xml
```

本模块以 root 读取该文件，并同步到：

```text
/data/local/tmp/scenens_interval
```

因此软件保存设置时不需要 root。模块是必需依赖。

同时同步 `fake_accessibility` 开关到：

```text
/data/local/tmp/scenens_fake_accessibility
```

默认值为 0；软件中开启“伪装已有无障碍权限”后才为 1。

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

### 前台包名输出

`foreground-watch.sh` 每 0.5 秒读取当前前台应用并写入：

```text
/data/user/0/com.omarea.vtools/files/foreground
```

供外部前台消费者读取。桌面包名也是合法前台，不会被跳过。

`service.sh` 使用 `sh` 启动 watcher，并用 PID 守卫和 15 秒 watchdog 自动重启；不再依赖 zip 解压后的可执行位。

亮屏时 watcher 会写入新的 `foreground_rev` 和 `/data/local/tmp/scenens_screen_on`，并后台执行 `EditorFileService` 唤醒 Scene 进程。1 秒后进程仍未起来时，用导出的 `SceneFreezeProvider` 做无通知兜底。这里刻意不手工启动 `AccessibilitySceneMode`：手工 `start-service` 的辅助服务没有经过系统绑定，`onServiceConnected` 不会执行，Scene 会在亮屏时误报“辅助服务已失效，请重新激活辅助服务！”。Relay 会按亮屏标记让 Scene 恢复悬浮窗。

## 构建

```sh
./build.sh
```

输出：

```text
SceneNS-v3.1.17.zip
```

## 安装

1. 安装 NoMount v2.3.1+；
2. 刷入 `SceneNS-v3.1.17.zip`；
3. 重启。

## 回滚

```sh
ksud module uninstall scene_ns
rm -rf /data/adb/systemrw
rm -f /data/user/0/com.omarea.vtools/files/foreground
reboot
```

## 说明

- 不修改 Scene APK；
- 不修改原始 system 分区；
- 不新增 SELinux 策略。
