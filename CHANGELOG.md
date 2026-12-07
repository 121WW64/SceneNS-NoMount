# Changelog

## v3.1.15

- 新增前台代次 `foreground_rev`，同包名也能触发 Scene 前台刷新；
- 屏幕亮起时强制刷新前台代次并拉起辅助服务；
- 修复熄屏再亮屏停在桌面/同一应用时悬浮窗不刷新；
- 保持无模块心跳、无 pkill、无 Activity 拉起。

## v3.1.13

- 重启/开机启动改为 `start-service` 拉起 `AccessibilitySceneMode`，不启动 Activity，不触发界面绘制；
- 去掉 `input keyevent` 和强制 `pkill`；
- fake 开关持久副本独立同步，修复 tmp 文件存在时持久副本不更新的问题。

## v3.1.12

- fake 开关增加 `/data/adb/systemrw/fake_accessibility` 持久副本；
- 重启 Scene 增加 ack 文件，启动改用 `cmd activity start-activity`；
- 增强重启后的进程/通知清理。

## v3.1.11

- 重启 Scene 增加 `pkill` 强制清理，确认旧进程不残留；
- 保留 3 秒通知消失间隔；
- 方便软件读取模块的 fake 开关状态。

## v3.1.10

- 重启 Scene 时先确认进程结束，再等待 3 秒拉起，通知栏会出现明确的消失间隔；
- 延迟编辑弹层去掉动画和自动聚焦，减少 WebUI 卡顿；
- 弹层打开期间暂停状态刷新；
- 保留长按和“修改延迟”按钮。

## v3.1.9

- 修复 WebUI 的 `webui.conf` 为空时 autostart/delay 不生效；
- 开机自启动从 NoMount 就绪检查中拆出，NoMount 异常也能拉起 Scene；
- WebUI 增加“修改延迟”按钮，保留长按修改；
- 新增 Scene 重启请求：软件写入 `restart_scene`，模块强制结束后台拉起并回到桌面；
- 重启状态存到 `/data/adb/systemrw/scene_restart_state`，避免重启后重复执行。

## v3.1.8

- 同步 helper 的 `fake_accessibility` 开关到 `/data/local/tmp/scenens_fake_accessibility`；
- 默认写入 0，软件默认不伪装无障碍；
- 切换开关后模块在 0.5 秒内同步。

## v3.1.7

- 恢复桌面包名为合法前台，不再跳过桌面；
- 监听周期从 1 秒改为 0.5 秒；
- 保留 v3.1.6 的 `sh` 启动、PID 守卫和 15 秒 watchdog；
- watcher 未启动或被杀后会自动恢复，避免卡在旧的桌面值。

## v3.1.6

- 修复 `foreground-watch.sh` 安装后权限不是可执行，`service.sh` 因 `-x` 检查而没有启动监听的问题；
- `service.sh` 改用 `sh` 启动，并加 PID 守卫和 15 秒 watchdog；
- 前台监听过滤所有桌面/Launcher 包名，桌面不会覆盖最后一个真实应用；
- 启动时如果旧值是桌面，直接清除，避免 Scene 继续显示桌面。

## v3.1.5

- 同步 LSPosed helper 的间隔设置到 `/data/local/tmp/scenens_interval`；
- helper 把设置保存在自己的 SharedPreferences，保存时不需要 root；
- 模块以 root 读取 helper 的 `shared_prefs/scenens.xml` 并同步给 Scene。

## v3.1.4

- 重构前台读取；
- `mCurrentFocus` 只在得到合法包名时使用；
- 拒绝中文窗口标题/非包名字符串；
- 通知栏、状态栏、SystemUI 覆盖时回退 `ResumedActivity`；
- 两次解析都非法时保留上一次有效前台，不写入错误值。

## v3.1.3

- 前台监听改为独立 `foreground-watch.sh`；
- 使用 `setsid` 脱离 service.sh，避免开机后监听进程退出；
- 前台读取优先使用 `mCurrentFocus`；
- 通知栏/状态栏等 `NotificationShade`/`SystemUI` 覆盖时回退到 `ResumedActivity`；
- 保留当前前台包名输出。

## v3.1.2

- WebUI 增加启动状态和调度参数；
- 增加桌面背景开关；
- 增加开机自动拉起 Scene，默认关闭；
- 长按设置延迟，默认 5 秒；
- 配置持久化到 `/data/adb/systemrw/webui.conf`；
- 输出当前前台包名到 Scene 数据目录；
- 依赖 NoMount v2.3.1+。

## v3.1.1

- 优化 WebUI 卡顿与壁纸闪烁；
- 底部导航透明化；
- 状态轮询 8 秒，页面隐藏暂停。

## v3.1.0

- 新增玻璃拟态 WebUI；
- 主页 / 设置双入口；
- 当前调度参数展示。

## v3.0.0

- 合并 SceneNS root shell 与 NoMount VFS；
- 移除 overlay/loop；
- 使用 NoMount VFS 重定向。

## v2.0.0

- systemrw 改为 NoMount VFS；
- 新增 NoMount v2.3.1+ 依赖。

## v1.0.x

- 旧 SceneNS 私有 mount namespace 版本。
