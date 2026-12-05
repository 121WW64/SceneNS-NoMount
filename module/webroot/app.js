(() => {
  "use strict";

  const $ = (sel, root = document) => root.querySelector(sel);
  const $$ = (sel, root = document) => Array.from(root.querySelectorAll(sel));
  const CFG = "/data/adb/systemrw/webui.conf";
  const MODULES = ["/data/adb/modules/scene_ns", "/data/adb/modules/systemrw"];

  const state = {
    config: { wallpaper: 0, autostart: 0, delay: 5 },
    status: null,
    loaded: false,
    busy: false,
    longPressTimer: 0,
    suppressClick: false,
  };

  let cbSeq = 0;
  function exec(command) {
    return new Promise((resolve) => {
      const cb = `_scenens_${Date.now()}_${cbSeq++}`;
      const done = (errno, stdout, stderr) => {
        delete window[cb];
        resolve({ errno: Number(errno), stdout: String(stdout || ""), stderr: String(stderr || "") });
      };
      window[cb] = done;
      try {
        if (typeof ksu !== "undefined" && ksu.exec) {
          ksu.exec(command, "{}", cb);
        } else {
          done(1, "", "KSU WebUI API not available");
        }
      } catch (error) {
        done(1, "", error && error.message ? error.message : String(error));
      }
    });
  }

  function toast(message) {
    if (typeof ksu !== "undefined" && ksu.toast) {
      try { ksu.toast(message); } catch (_) {}
    }
    const el = $("#toast");
    el.textContent = message;
    el.classList.add("show");
    clearTimeout(toast.timer);
    toast.timer = setTimeout(() => el.classList.remove("show"), 2100);
  }

  function escapeShellValue(value) {
    return String(value).replace(/'/g, "'\\''");
  }

  async function setConfig(key, value) {
    const safeKey = String(key).replace(/[^a-z_]/gi, "");
    const safeValue = /^\d+$/.test(String(value)) ? String(value) : "0";
    const cmd = [
      `CFG=${CFG}`,
      `mkdir -p /data/adb/systemrw 2>/dev/null`,
      `touch "$CFG" 2>/dev/null`,
      `TMP="$CFG.tmp"`,
      `grep -v '^${safeKey}=' "$CFG" > "$TMP" 2>/dev/null || true`,
      `printf '%s\\n' '${safeKey}=${safeValue}' >> "$TMP"`,
      `mv -f "$TMP" "$CFG"`,
    ].join("; ");
    const result = await exec(cmd);
    if (result.errno !== 0) {
      throw new Error(result.stderr || "写入配置失败");
    }
  }

  function parseKv(text) {
    const out = {};
    String(text || "").split(/\r?\n/).forEach((line) => {
      const idx = line.indexOf("=");
      if (idx > 0) out[line.slice(0, idx).trim()] = line.slice(idx + 1).trim();
    });
    return out;
  }

  async function readStatus() {
    const cmd = [
      `CFG=${CFG}`,
      `NM=/data/adb/modules/nomount/bin/nm`,
      `echo "NM_VERSION=$($NM version 2>/dev/null)"`,
      `echo "NM_RULES=$($NM rule list 2>/dev/null | wc -l | tr -d ' ')"`,
      `echo "SCENE_PID=$(pidof scene-daemon 2>/dev/null | awk '{print $1}')"`,
      `echo "SCHED=$(cat /proc/sys/walt/sched_boost 2>/dev/null)"`,
      `echo "SF_CPUS=$(cat /dev/cpuset/top-app/sf/cpus 2>/dev/null)"`,
      `echo "RENDER_CPUS=$(cat /dev/cpuset/top-app/render/cpus 2>/dev/null)"`,
      `echo "GOV=$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null)"`,
      `echo "CPU0_MIN=$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_min_freq 2>/dev/null)"`,
      `echo "CPU0_MAX=$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq 2>/dev/null)"`,
      `echo "FS=$(stat -f -c %T /system 2>/dev/null)"`,
      `echo "OVERLAY=$(mount 2>/dev/null | grep -c ' /system ')"`,
      `echo "AUTOSTART=$(sed -n 's/^autostart=//p' "$CFG" 2>/dev/null | tail -1)"`,
      `echo "DELAY=$(sed -n 's/^delay=//p' "$CFG" 2>/dev/null | tail -1)"`,
      `echo "WALLPAPER=$(sed -n 's/^wallpaper=//p' "$CFG" 2>/dev/null | tail -1)"`,
      `echo "WALLPAPER_FILE=$(ls -l /data/system/users/0/wallpaper 2>/dev/null | awk '{print $5}')"`,
    ].join("; ");
    const result = await exec(cmd);
    if (result.errno !== 0 && !result.stdout) {
      throw new Error(result.stderr || "无法读取状态");
    }
    const raw = parseKv(result.stdout);
    const num = (v, fallback) => {
      const n = parseInt(v, 10);
      return Number.isFinite(n) ? n : fallback;
    };
    return {
      nmVersion: raw.NM_VERSION || "",
      nmRules: num(raw.NM_RULES, 0),
      scenePid: raw.SCENE_PID || "",
      schedBoost: raw.SCHED || "—",
      sfCpus: raw.SF_CPUS || "—",
      renderCpus: raw.RENDER_CPUS || "—",
      governor: raw.GOV || "—",
      cpu0Min: raw.CPU0_MIN || "",
      cpu0Max: raw.CPU0_MAX || "",
      fs: raw.FS || "—",
      overlay: raw.OVERLAY || "0",
      config: {
        autostart: num(raw.AUTOSTART, 0) ? 1 : 0,
        delay: num(raw.DELAY, 5),
        wallpaper: num(raw.WALLPAPER, 0) ? 1 : 0,
      },
      wallpaperSize: raw.WALLPAPER_FILE || "",
    };
  }

  function setSwitch(button, enabled) {
    button.setAttribute("aria-checked", enabled ? "true" : "false");
  }

  function ensureWallpaperImage(force = false) {
    const layer = $("#wallpaperLayer");
    if (!force && layer.style.backgroundImage) return;
    if (force) layer.style.backgroundImage = "";
    const url = `wallpaper.jpg?t=${Date.now()}`;
    const image = new Image();
    image.onload = () => {
      layer.style.backgroundImage = `url("${url}")`;
      layer.classList.add("ready");
    };
    image.onerror = () => {
      layer.style.backgroundImage = "";
      layer.classList.remove("ready");
    };
    image.src = url;
  }

  function applyWallpaper(enabled, force = false) {
    document.body.classList.toggle("use-wallpaper", Boolean(enabled));
    if (enabled) ensureWallpaperImage(force);
  }

  function renderStatus(status) {
    state.status = status;
    const card = $("#statusCard");
    const badge = $("#statusBadge");
    const icon = $("#statusIcon");
    const title = $("#statusTitle");
    const sub = $("#statusSub");
    const meta = $("#statusMeta");

    const healthy = Boolean(status.nmVersion) && status.nmRules > 0 && status.fs === "erofs" && status.overlay === "0";
    card.classList.toggle("is-ok", healthy);
    card.classList.toggle("is-bad", !healthy);
    badge.classList.remove("checking", "ok", "bad");
    badge.classList.add(healthy ? "ok" : "bad");
    badge.textContent = healthy ? "运行正常" : "需要检查";
    icon.classList.remove("checking", "bad");
    icon.classList.toggle("bad", !healthy);
    icon.innerHTML = healthy
      ? '<svg viewBox="0 0 24 24"><path d="m5 12.5 4.2 4.2L19 7" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/></svg>'
      : '<svg viewBox="0 0 24 24"><path d="M12 8v5m0 3.2v.1M10.3 3.9 2.8 17a2 2 0 0 0 1.8 3h14.8a2 2 0 0 0 1.8-3L13.7 3.9a2 2 0 0 0-3.4 0Z" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/></svg>';

    if (healthy) {
      title.textContent = "启动成功";
      sub.textContent = status.scenePid
        ? "NoMount VFS 已接管，Scene 守护进程运行中。"
        : "NoMount VFS 已接管，Scene 尚未启动。";
    } else if (!status.nmVersion) {
      title.textContent = "启动异常";
      sub.textContent = "NoMount 未就绪，请先安装 NoMount v2.3.1+。";
    } else if (status.nmRules < 1) {
      title.textContent = "等待规则";
      sub.textContent = "NoMount 已就绪，但尚未发现重定向规则。";
    } else {
      title.textContent = "启动异常";
      sub.textContent = `当前 system=${status.fs}，overlay 挂载数=${status.overlay}。`;
    }

    meta.textContent = `NoMount ${status.nmVersion || "未连接"} · Scene ${status.scenePid ? "PID " + status.scenePid : "未启动"}`;

    $("#paramBoost").textContent = status.schedBoost;
    $("#paramCpus").textContent = `${status.sfCpus} / ${status.renderCpus}`;
    $("#paramGovernor").textContent = status.governor;
    $("#paramScene").textContent = status.scenePid || "未启动";
    $("#paramRules").textContent = String(status.nmRules);
    $("#paramSystem").textContent = status.fs;
    $("#nmVersionInfo").textContent = status.nmVersion || "未连接";
    $("#fsInfo").textContent = status.fs;
    $("#lastUpdate").textContent = new Date().toLocaleTimeString("zh-CN", { hour12: false });

    setSwitch($("#wallpaperToggle"), status.config.wallpaper);
    setSwitch($("#autostartToggle"), status.config.autostart);
    $("#delayValue").textContent = String(status.config.delay);
    state.config = { ...status.config };
    applyWallpaper(status.config.wallpaper);
  }

  async function refreshStatus(silent = false) {
    if (state.busy) return;
    state.busy = true;
    try {
      const status = await readStatus();
      renderStatus(status);
      state.loaded = true;
    } catch (error) {
      if (!state.loaded) {
        const title = $("#statusTitle");
        const sub = $("#statusSub");
        const badge = $("#statusBadge");
        title.textContent = "连接失败";
        sub.textContent = "请从 KernelSU / SukiSU 的 WebUI 打开本页面。";
        badge.textContent = "未连接";
        badge.classList.remove("checking", "ok");
        badge.classList.add("bad");
      }
      if (!silent) toast(error.message || "读取状态失败");
    } finally {
      state.busy = false;
    }
  }

  async function toggleWallpaper() {
    const next = state.config.wallpaper ? 0 : 1;
    const button = $("#wallpaperToggle");
    setSwitch(button, next);
    try {
      await setConfig("wallpaper", next);
      state.config.wallpaper = next;
      if (next) {
        const cmd = `for d in ${MODULES.join(" ")}; do [ -d "$d/webroot" ] && cp -f /data/system/users/0/wallpaper "$d/webroot/wallpaper.jpg" 2>/dev/null; done; ls -l /data/system/users/0/wallpaper 2>/dev/null | awk '{print $5}'`;
        const result = await exec(cmd);
        if (result.errno !== 0 || !result.stdout.trim()) {
          toast("未找到可读取的桌面壁纸，已保存开关");
        }
      }
      applyWallpaper(next, next);
      toast(next ? "已使用桌面背景" : "已恢复渐变背景");
    } catch (error) {
      setSwitch(button, state.config.wallpaper);
      toast(error.message || "保存失败");
    }
  }

  async function toggleAutostart() {
    const next = state.config.autostart ? 0 : 1;
    const button = $("#autostartToggle");
    setSwitch(button, next);
    try {
      await setConfig("autostart", next);
      state.config.autostart = next;
      toast(next ? "已开启开机自动拉起 Scene" : "已关闭开机自动拉起 Scene");
    } catch (error) {
      setSwitch(button, state.config.autostart);
      toast(error.message || "保存失败");
    }
  }

  function openDelayDialog() {
    const modal = $("#delayModal");
    const input = $("#delayInput");
    input.value = String(state.config.delay || 5);
    modal.hidden = false;
    setTimeout(() => input.focus(), 80);
  }

  function closeDelayDialog() {
    $("#delayModal").hidden = true;
  }

  async function confirmDelay() {
    const input = $("#delayInput");
    let value = parseInt(input.value, 10);
    if (!Number.isFinite(value)) value = 5;
    value = Math.max(0, Math.min(3600, value));
    try {
      await setConfig("delay", value);
      state.config.delay = value;
      $("#delayValue").textContent = String(value);
      closeDelayDialog();
      toast(`已保存：开机后 ${value} 秒拉起 Scene`);
    } catch (error) {
      toast(error.message || "保存失败");
    }
  }

  function bindLongPress(element, callback) {
    const start = (event) => {
      if (event.button !== undefined && event.button !== 0) return;
      state.suppressClick = false;
      clearTimeout(state.longPressTimer);
      state.longPressTimer = setTimeout(() => {
        state.suppressClick = true;
        callback();
      }, 560);
    };
    const cancel = () => clearTimeout(state.longPressTimer);
    element.addEventListener("pointerdown", start);
    element.addEventListener("pointerup", cancel);
    element.addEventListener("pointercancel", cancel);
    element.addEventListener("pointerleave", cancel);
    element.addEventListener("touchstart", start, { passive: true });
    element.addEventListener("touchend", cancel, { passive: true });
    element.addEventListener("touchcancel", cancel, { passive: true });
    element.addEventListener("contextmenu", (event) => event.preventDefault());
  }

  function showPage(name) {
    $$(".page").forEach((page) => {
      const active = page.id === `page-${name}`;
      page.hidden = !active;
      page.classList.toggle("is-active", active);
    });
    $$(".nav-btn").forEach((button) => button.classList.toggle("is-active", button.dataset.page === name));
    window.scrollTo({ top: 0, behavior: "smooth" });
  }

  function bindEvents() {
    $$(".nav-btn").forEach((button) => button.addEventListener("click", () => showPage(button.dataset.page)));
    $("#refreshBtn").addEventListener("click", () => refreshStatus(false));
    $("#wallpaperToggle").addEventListener("click", toggleWallpaper);

    $("#autostartToggle").addEventListener("click", (event) => {
      if (state.suppressClick) {
        state.suppressClick = false;
        event.preventDefault();
        return;
      }
      toggleAutostart();
    });
    bindLongPress($("#autostartRow"), openDelayDialog);
    bindLongPress($("#autostartToggle"), openDelayDialog);
    $("#delayButton").addEventListener("click", openDelayDialog);

    $("#cancelDelay").addEventListener("click", closeDelayDialog);
    $("#confirmDelay").addEventListener("click", confirmDelay);
    $("#delayInput").addEventListener("keydown", (event) => {
      if (event.key === "Enter") confirmDelay();
    });
    $$("[data-close='delay']").forEach((el) => el.addEventListener("click", closeDelayDialog));
    document.addEventListener("keydown", (event) => {
      if (event.key === "Escape" && !$("#delayModal").hidden) closeDelayDialog();
    });
  }

  bindEvents();
  refreshStatus(true);
  setInterval(() => { if (!document.hidden) refreshStatus(true); }, 8000);
  document.addEventListener("visibilitychange", () => { if (!document.hidden) refreshStatus(true); });
})();
