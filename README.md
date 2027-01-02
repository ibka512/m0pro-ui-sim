# m0pro-ui

为山灵 **Shanling M0 Pro**（Ingenic X1000E / 64 MB RAM / 240×240 屏）编写的开源 **C11 自定义触控播放器界面**，同时支持 **浏览器在线试玩（WebAssembly）**、**macOS 桌面模拟器（SDL2）** 与 **真机交叉编译（MIPS32r2 Linux）**。

> **免责声明 / Disclaimer**
> 本项目为个人非官方开源项目，与山灵（Shanling）无隶属关系。仓库**不包含**任何原厂固件文件、签名密钥、sysroot 库或第三方版权音频。上机测试请自行备份并承担风险；在 TF 卡上**删除 `m0pro-ui.marker`** 即可回退原厂界面或 Rockbox。

- **在线试玩（WebAssembly）**：<https://ibka512.github.io/m0pro-ui-sim/>
  （内置作者 `ib_ka` 本人授权的 7 首原创曲目与 96kbps MP3 试听；其余截图使用纯程序生成封面）
- **真机运行包（Releases）**：<https://github.com/ibka512/m0pro-ui-sim/releases>（最新：`v0.47` pre-release）
- **首次刷入与回退教程**：见 [FLASHING.md](FLASHING.md)（纯本地补丁脚本见 `tools/patch_update_bin.py`）
- **核心内存占用**：实测 `1.43 MB`（`1,503,464 B`，严格控制在 `1.50 MB` 以内）
- **当前版本**：Fix 47（v0.47 pre-release：扩展至 24 种音频后缀 + `.mp4/.mkv/.webm` 纯音频扫描 + 非 MP3 时长防误判；含 Fix 34–46 全部功能）

---

## 界面预览（240×240 实机像素）

| 选歌页（弧形月牙） | 播放页（顶部标题 + 开放封面） | 同步歌词页 | 播放队列（透视缩略图） |
| :---: | :---: | :---: | :---: |
| ![List](docs/screenshots/01-list.png) | ![Now Playing](docs/screenshots/03-now-playing.png) | ![Lyrics](docs/screenshots/06-lyrics.png) | ![Queue](docs/screenshots/12-queue.png) |

---

## 主要特性

- **全屏封面播放页（顶部标题）**：歌名与 `歌手 · 专辑 ▸` 位于顶部并配柔和暗角，中间整块封面留给主视觉；**点中间封面进歌词**，**点 `歌手 · 专辑` 弹出底部双大卡**查看该歌手全部歌曲或整张专辑（含首数，支持真实大曲库）。
- **弧形月牙选歌页（方案 E）**：右侧透视列表配左侧实时预览封面，支持 **曲目 / 音乐人 / 专辑 / 文件夹** 四页切换及三拍滑动转场；**点左侧封面直接播放当前高亮曲目**。
- **物理滚轮 6 档连转加速**：慢拧 1 格 1 首，连续快拧按 `1 → 2 → 4 → 12 → 32 → 64` 首/格加速（半圈连滚窗口 `0.28s`），反向或停顿自动复位；播放页/歌词页滚轮自动改为音量调节，锁屏下忽略滚轮防误触。
- **中/英/日混排与标签解析**：支持 ID3 / Vorbis / FLAC / MP3 / WAV 时长与内嵌封面解析，英文 + 中文拼音 A–Z 混排与日文假名五十音排序。
- **蓝牙真机闭环与极速选歌（Fix 34–39）**：
  - **供电点亮（Fix 37，真机已验证）**：反汇编原厂 `shanling-play` 确认蓝牙 `axp2101_aldo1` 供电开关为 `/dev/shanling_dac` `ioctl(0xc0044d0e)`（`val=1` 开 / `0` 关，修复 sysfs 只读与无 `amixer` 导致 `OP_H5_SYNC` 超时的问题），消除 `hci0` 失败循环阻塞（Fix 35）。
  - **关机自动断连（Fix 38，真机已验证）**：连上耳机后每 `2.5s` 非阻塞后台轮询 `bluetoothctl info <MAC>`，连续 2 次 `Connected: no` 自动暂停并切回有线 `outputway=0`。
  - **2,999 首歌选歌提速（Fix 34 & 38，真机已验证）**：选歌页 `112×112` 预览封面直解 + `16ms` 即时触发；右侧隐形直达定位条（`0%→100%` 瞬移 + 居中首字浮窗）+ 6 档滚轮加速（`1→2→4→12→32→64` 首/格，半圈连滚窗口 `0.28s`）。
  - **D-Bus 编码与 Synclink（Fix 39，待真机实测）**：从 `system.ubi` 提取 `/usr/lib/libbtctl.so` 确认精确 D-Bus 接口，通过系统自带 `/usr/bin/dbus-send` 非阻塞下发 `SetCodecPriority`、`SetLDACQuality` 与 `SetSynclink`。
- **蓝牙设备列表与真实连接状态（Fix 40，真机已验证）**：已配对/扫描设备扩到 16 台，支持触摸拖动与滚轮滚动；点击先显示「连接中」，仅在 `bluetoothctl info` 返回 `Connected: yes` 时显示「已连」，15 秒超时回退；扫描改后台执行不卡界面。
- **待机续航与亮度防黑屏（Fix 41–42，真机已验证面板睡眠与亮度下限）**：锁屏后主循环改为 `poll()` 事件驱动（无人操作时 30 秒才醒一次，有输入立即醒），锁屏发 `FBIOBLANK` 让面板睡眠、不再写 TF 卡；暂停锁屏 15 秒后给 ES9219C 断电，解锁/播放前自动上电；蓝牙开而 60 秒无连接自动关供电；亮度最低 35% 且真机只由硬件背光调光，杜绝双重压暗黑屏。
- **蓝牙接收 Rx / USB DAC 锁屏不断声（Fix 43，待真机复测）**：仅在无外部音频输入时才允许锁屏给 DAC 断电；BT Rx（`usbdacbtplay`）或 USB DAC 工作时锁屏保持 DAC 供电。
- **手机端音量与秒亮唤醒（Fix 44，待真机复测）**：蓝牙连接后自动定位 BlueZ `MediaTransport1` 并轮询 AVRCP 绝对音量（亮屏 1 s / 锁屏 6 s，0–127 映射 0–100%），手机/平板音量键可直接调播放器音量；息屏后按下电源/旋钮**瞬间亮屏**（双击/三击快捷键保留，单按不再被 0.3 s 判定窗口拖延）；`FBIOBLANK` 面板唤醒耗时记入日志便于量化。
- **UI 七项精修（Fix 45）**：EQ 拆为独立大控件页（`< 预设 >`、5 根宽频段列、大 `−`/`+` 按钮与滚轮 ±1 dB 精调，声音页保留曲线预览卡）；选歌页移除右侧直滑条，改用沿月牙圆弧滑动的快跳滑轨；高级与更新改 7 项透视滚轮；蓝牙页精简标题、放大「扫描」按钮、「发射 Tx / 接收 Rx」改为「播放 / 解码」、移除设备列表蓝牙图标并改透视滚轮；阅读器书架改透视滚轮并删「B 退出」；阅读正文固定大字号 + 暖灰暗底，精简弹窗为「拨动滚轮进行调节。」（菜单打开时滚轮调音量）+ 三键，并修中文行首逗号换行；全页面统一右上角环形电量条位置并由 5 段改为 7 段。
- **音频格式扩展与纯音频容器扫描（Fix 47，待真机实测）**：真机与模拟器扫描清单由 9 种统一扩展至 **24 种**（新增 `opus / aiff / aif / wma / alac / m4b / mp2 / wv / tta / tak / mpc / dts` 及 `.mp4 / .mkv / .webm` 纯音轨播放）；修复非 MP3 容器被误当 MP3 帧头算出假时长的问题（核心内存 `+0 B`）。
- **「软件」入口与打砖块小游戏（Fix 46）**：原「阅读器」入口改为「软件」，通过透视滚轮选择「打砖块」或「阅读器」；致敬 iPod Classic 的 5×6 彩色打砖块支持滚轮操控（**向下拨=向左，向上拨=向右**）与横拖挡板、多关加速与防息屏。
- **热路径性能优化与封面去重（Fix 33–34）**：播放态齿边圆（cookie）实心快填 + 代数法算 `8θ`（去除每像素 `atan2f/sinf/cosf`）、`O(1)` 字形哈希表、播放页稳态局部重绘（`y=152..240` 跳过顶部 63% 像素，切页自动回全帧，自检逐像素 `memcmp` 校验零残影）、堵掉同一封面 2–4 次重复解码与单槽互踩、后台解码线程降优先级（不抢 `hciplayer` 音频）。
- **原生 `240×240` 高清封面与异步解码**：复用 `bg_scaled` 缓存直接解码原生 `240×240`（零额外核心大内存）+ 流式盒式均值/双线性缩放与居中裁切；单后台 `pthread` 工作线程异步解码（最新请求覆盖），避免快滚掉帧。
- **CUE 整轨展开与 `0ms` 无缝切轨（Fix 31–32）**：自动匹配同目录 `.cue` / `.CUE`，把整轨 FLAC/APE 展开成虚拟独立曲目（保留真实音频路径以复用封面，核心内存 `+0 B`），同文件内切歌直接发 `{mcl-seek\<起始秒>}` 秒切并按单轨时长推进、播完自动跳下一轨。
- **原厂剩余功能接线（Fix 31，除 A–B 复读）**：设置页新增「高级与更新」（4.4mm 平衡输出切换、ReplayGain 回放增益、DSD 模式 D2P/DoP/Native、拔耳机自动暂停、睡眠定时自动关机、Synclink 开关、TF 卡 `update.bin` 双击确认重启入口），并补齐 RTC 时钟同步、USB 三模（存储 / DAC / 充电）、USB OTG `/mnt/usb` 扫描与蓝牙首次 `pair → trust → connect`。
- **面向低算力芯片优化**：240 列波浪进度条查表、240 行月牙弧线查表、预缩放背景缓存、融合调光 + RGB565 输出、静止时跳过重绘。
- **附加功能**：播放队列强透视与置顶、同步/纯文/空歌词状态、系统设置（EQ/增益/蓝牙界面/USB/时钟表盘）、口袋 TXT 阅读器（UTF-8 / GBK）。
- **真机与未闭环说明（诚实透明）**：
  - **已真机验证**：Fix 34–38 蓝牙供电与自动断连/快滚选歌、Fix 40 蓝牙 16 台滑动与真实连接状态、Fix 41–42 面板睡眠（`v0.44` 日志实测 `FBIOBLANK` 唤醒 `227–230ms`、`[DAC] standby power=0 rc=0`）与亮度下限防黑屏。
  - **待真机复测**：Fix 43（BT Rx / USB DAC 锁屏不断声）、Fix 44（手机/平板 AVRCP 音量与秒亮手感）、Fix 45（7 项 UI 精修与 7 段电量环）、Fix 46（「软件」菜单与打砖块滚轮方向/手感；最高分暂为本次运行内记忆）、Fix 47（新增音频后缀与 `.mp4/.mkv/.webm` 纯音频在原厂 `hciplayer` 下的实际出声与拖动进度；新格式内嵌标签/封面暂只做安全兜底退回文件名显示）。
  - **未闭环**：`SetCodecPriority` / `SetLDACQuality` / Synclink 手机遥控待真机验证；TF 卡固件升级入口目前仅安全保存状态并重启，不擅自写未核验的 `/update-ing`。

---

## 编译与运行

### 1. macOS 桌面模拟器（SDL2）

依赖：Xcode Command Line Tools、`sdl2`（`brew install sdl2`）。

```bash
make all
./build/m0pro-sim
# 可选：加载本地音乐目录
./build/m0pro-sim --music-dir /path/to/your/music
```

### 2. 浏览器 WebAssembly 版

推送至 `main` 后，GitHub Actions（`.github/workflows/deploy.yml`）会自动使用 Emscripten `3.1.74` 编译并部署至 GitHub Pages。

### 3. Linux 自检与 M0 Pro 真机交叉编译（MIPS32r2）

- 无头自检（需要 `freetype2`）：
  ```bash
  make linux-check
  ./build/m0pro-linux-check --self-test
  ```
- 交叉编译真机二进制（需要 `zig` 及你**自行从设备提取**的 `sysroot`，本仓库不提供原厂库文件）：
  ```bash
  make mipsel MIPS_SYSROOT=/path/to/your/m0pro-sysroot
  ```
  产物：`build/m0pro-ui-mipsel`（ELF32 LE MIPS32r2 hard-float，glibc 2.16）。

---

## 真机部署与回滚说明

1. 备份 TF 卡上现有的 `m0pro-ui` 与 `m0pro-ui.log`。
2. 将编译好的 `m0pro-ui-mipsel` 复制为 TF 卡根目录的 `m0pro-ui`，并核对 SHA-256。
3. 保留 `m0pro-ui.marker` 即可启动自定义界面；**删掉 `m0pro-ui.marker` 即可立即回到原厂界面或 Rockbox**。

更多硬件与设计说明见 [DESIGN.md](DESIGN.md)、[FIRMWARE_NOTES.md](FIRMWARE_NOTES.md) 与 [开发踩坑与解法总汇](docs/POSTMORTEM.md)。

---

## License

[MIT](LICENSE) © 2026 ibka512
