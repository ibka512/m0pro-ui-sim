# m0pro-ui

为山灵 **Shanling M0 Pro**（Ingenic X1000E / 64 MB RAM / 240×240 屏）编写的开源 **C11 自定义触控播放器界面**，同时支持 **浏览器在线试玩（WebAssembly）**、**macOS 桌面模拟器（SDL2）** 与 **真机交叉编译（MIPS32r2 Linux）**。

> **免责声明 / Disclaimer**
> 本项目为个人非官方开源项目，与山灵（Shanling）无隶属关系。仓库**不包含**任何原厂固件文件、签名密钥、sysroot 库或第三方版权音频。上机测试请自行备份并承担风险；在 TF 卡上**删除 `m0pro-ui.marker`** 即可回退原厂界面或 Rockbox。

- **在线试玩（WebAssembly）**：<https://ibka512.github.io/m0pro-ui-sim/>
  （内置作者 `ib_ka` 本人授权的 7 首原创曲目与 96kbps MP3 试听；其余截图使用纯程序生成封面）
- **真机运行包（Releases）**：<https://github.com/ibka512/m0pro-ui-sim/releases/latest>
- **首次刷入与回退教程**：见 [FLASHING.md](FLASHING.md)（纯本地补丁脚本见 `tools/patch_update_bin.py`）
- **核心内存占用**：实测 `1.43 MB`（`1,501,576 B`，严格控制在 `1.50 MB` 以内）
- **当前版本**：Fix 30（原生 `240×240` 高清封面 + 后台线程异步解码 + 蓝牙底层初版接线）

---

## 界面预览（240×240 实机像素）

| 选歌页（弧形月牙） | 播放页（顶部标题 + 开放封面） | 同步歌词页 | 播放队列（透视缩略图） |
| :---: | :---: | :---: | :---: |
| ![List](docs/screenshots/01-list.png) | ![Now Playing](docs/screenshots/03-now-playing.png) | ![Lyrics](docs/screenshots/06-lyrics.png) | ![Queue](docs/screenshots/12-queue.png) |

---

## 主要特性

- **全屏封面播放页（顶部标题）**：歌名与 `歌手 · 专辑 ▸` 位于顶部并配柔和暗角，中间整块封面留给主视觉；**点中间封面进歌词**，**点 `歌手 · 专辑` 弹出底部双大卡**查看该歌手全部歌曲或整张专辑（含首数，支持真实大曲库）。
- **弧形月牙选歌页（方案 E）**：右侧透视列表配左侧实时预览封面，支持 **曲目 / 音乐人 / 专辑 / 文件夹** 四页切换及三拍滑动转场；**点左侧封面直接播放当前高亮曲目**。
- **物理滚轮 5 档连转加速**：慢拧 1 格 1 首，连续快拧按 `1 → 2 → 4 → 8 → 16` 首/格加速，反向或停顿 `0.18s` 自动复位；播放页/歌词页滚轮自动改为音量调节，锁屏下忽略滚轮防误触。
- **中/英/日混排与标签解析**：支持 ID3 / Vorbis / FLAC / MP3 / WAV 时长与内嵌封面解析，英文 + 中文拼音 A–Z 混排与日文假名五十音排序。
- **原生 `240×240` 高清封面与异步解码**：复用 `bg_scaled` 缓存直接解码原生 `240×240`（零额外核心大内存）+ 流式盒式均值/双线性缩放与居中裁切；单后台 `pthread` 工作线程异步解码（最新请求覆盖），避免快滚掉帧。
- **面向低算力芯片优化**：240 列波浪进度条查表、240 行月牙弧线查表、预缩放背景缓存、融合调光 + RGB565 输出、静止时跳过重绘。
- **附加功能**：播放队列强透视与置顶、同步/纯文/空歌词状态、系统设置（EQ/增益/蓝牙界面/USB/时钟表盘）、口袋 TXT 阅读器（UTF-8 / GBK）。
- **蓝牙状态说明（诚实透明）**：Fix 29 已接入原厂 Realtek/BlueZ/`bluealsa` 启停、`bluetoothctl` 扫描/连接、`/mnt/data/asound.conf` 与 `hciplayer` 输出路由（`{mcl-setoutputway\1}`），去掉了假设备列表；目前**待真机实测验证**，新耳机首次 `pair/trust` 与 `libbtctl.so` LDAC/SBC 档位 D-Bus 切换仍在后续完善中。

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
