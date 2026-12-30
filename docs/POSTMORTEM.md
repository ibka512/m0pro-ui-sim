# Shanling M0 Pro 自定义 UI（`m0pro-ui`）踩坑与解决方案总汇

> 整理日期：2026-12-30（UTC+8）｜基于项目开发日志、只读固件分析与 22/22 回归验收记录汇总，不含猜测。
> 开源仓库：<https://github.com/ibka512/m0pro-ui-sim>（MIT，最新 `c153792` / Release `v0.26`）

---

## 一、底层硬件与音频链路（反汇编内核 + 原厂播放器破案）

| 遇到的问题 | 真实根因 | 解决方案 |
|---|---|---|
| 1. 调 ALSA 音量无效、一直静音 | 真机 `ALSA elems=0`，双 ES9219C 根本不走 ALSA mixer | 反汇编 `mtd3.bin -> vmlinux (0x80388e38)` 找到 `/dev/shanling_dac` 三个关键 `ioctl`：`0xc0044d1a` 上电、`0xc0044d1f` 静音/解静音、`0xc0044d00` 音量（`101` 级衰减表，`50=-25dB` 安全值） |
| 2. 发了 `dacpwr(1)` + `set_mute(0)` 返回 `rc=0` 仍无声 | 开机默认 `output_mode == 0`（未选择通道），内核 `ES9219_dac_pwr(1)` 直接跳走跳过全部功放 GPIO 和 59 条 I2C 初始化 | 启动序列**最先**调用 `ioctl(dac_fd, 0xc0044d1c, &out_mode)` 设为 `1`（3.5mm 单端），再上电 → 等 `30ms` → 设安全音量 → 解静音，真机立即出声 |
| 3. `hciplayer` 音量只有左声道或无效 | `{mcl-setvol\%d}` 实为 `(right << 8) \| left` 双声道打包，之前只传了单值（如 `60`）导致右声道为 `0` | 修复 `hci_fmt_vol()` 双声道打包（`50% -> 12850`），并反汇编确认有线模式 `outputway=0` 无双重软件衰减 |
| 4. 只能播第 1 首，切歌无反应 | `hciplayer` 主循环只在收到 `{mcl-stop\null}` 后退出并读新路径；直接发 `set-songurl` 不会被播放 | 切歌改为先发 `mcl-stop`，等收到 `{player-stopstatus\exit}`（350ms 超时兜底）后再发最新歌曲 `set-songurl` + `mcl-play`（连切自动合并为最后一首） |
| 5. 暂停状态切歌会自动播放，图标却仍是暂停 | 原厂 `hciplayer` 收到 `set-songurl` 会自动开播 | `platform_linux_m0pro.c` 新增 `st->needs_load`：暂停切歌只发 `mcl-stop` 并标记待加载，等真正按播放键才下发 `set-songurl + mcl-play`（带 `seek`） |
| 6. UI 写了 5 档 DAC 滤波，内核不认 | 反汇编 `0xc0044d19` 发现内核 `sltiu $2, $4, 2`，只支持 `0`（快滚降线性）和 `1`（混合快滚降） | UI 收敛为真实的 2 档滤波，并接入高增益（`0xc0044d0d`，切换前后自动静音防爆音）、左右声道平衡（`0xc0044d00` 只衰减对侧）与 10 段 EQ（`mcl-seteq`） |
| 7. 关机/重启时 `hciplayer` 报 `SIGABRT` | 未停播就直接 `poweroff`/`reboot` | `platform_power_action_cb` 在 `sync` 前先发 `mcl-stop`（最多等 150ms）、关闭 socket 并静音 DAC |

---

## 二、物理输入与交互体验

| 遇到的问题 | 真实根因 | 解决方案 |
|---|---|---|
| 8. 物理滚轮转了没反应 | `rotary-keys/input1` 不报 `REL_WHEEL`，而是报 `EV_KEY` 原始两相信号 `code=2 (KEY_1)`、`code=3 (KEY_2)` | 实现同时兼容 4 边沿 Gray 正交解码与单键独立脉冲的 `m0_rotary_key_step()`（数学互斥防双触发），忽略 `val=2` 自动连发 |
| 9. 单按滚轮熄屏后秒醒 / 亮屏后秒锁 | `event1 (axp2101-pek)` 与 `event2 (gpio-keys)` 同时声明并上报 `KEY_POWER (116)`；帧卡顿时用 `monotonic_ms()` 防抖失效 | 改用内核事件时间戳 `ev.time` + 按设备 `held[]` 状态去重（双端全松开才允许下次触发） |
| 10. 双击/三击旋钮快捷键完全不响应 | 真机旋钮按键走 `KEY_POWER` 未接多击窗口，且 `m0_pwr_dedupe_step()` 冷却 `350ms` 直接吞掉连击 | 冷却降至 `100ms`（保留 `any_held` 防抖），新增 `register_power_click()`（`0.30s` 窗口：单按锁/醒、双击播/停、三击下一曲且不误锁屏） |
| 11. 音量滚轮方向反了 | 实机顺时针旋转 `+1` 导致音量反向 | 播放页/歌词页/快捷控制页改为 `-step * 2`，选歌页方向保持 `+1` 下移 |
| 12. 约 3,000 首曲库，滚轮半圈选歌太慢 | 原加速上限只有 `burst=3` | 改为 5 档连转加速（`1→2→4→8→16` 首/格，反向或停顿 `>=0.18s` 自动复位为 1） |
| 13. 选歌页点左侧封面，跳去了右边同高度未选中行 | `M0_GEST_PENDING_LIST` 直接用 `wheel_hit_row(ev->y)`，未判断点击位置是否在左侧封面区 | 点击与长按判定均新增 `ev->x < arc_ellipse_x(ev->y)`：点弧线左侧封面直接播放/操作当前高亮曲目 `ui->list_cursor` |
| 14. 口袋误触滚轮调音量/亮屏 | 熄屏状态下未屏蔽滚轮输入 | 锁屏状态完全忽略滚轮和方向键，仅响应 `KEY_POWER` 或点击唤醒 |

---

## 三、启动、刷机与安全回退

| 遇到的问题 | 真实根因 | 解决方案 |
|---|---|---|
| 15. 装了 Rockbox 双系统后，原厂「系统更新」不进刷机 | Rockbox `bootloader/x1000/main.c` 只认 `0x524543`（Rockbox 恢复菜单），未处理原厂重启标记且未定义 `OF_RECOVERY_NAME` | 整理 3 处最小补丁 `m0pro-bl-recovery.patch`（处理 `0x1a1a` 跳原厂 recovery）；并提醒用户先用 `create_backup.txt` 备份 `mtd0..6`（实测 14 份备份零坏块） |
| 16. 刷坏 UI 怎么办、如何免刷机升级 | 直接覆盖 `/usr/bin/shanling-play` 风险高且每次改 UI 都要重刷 | 采用 Route A 安全分流：保留原厂 `shanling-play`，只在 `/etc/init.d/S90play` 判断 TF 卡是否存在 `m0pro-ui` + `m0pro-ui.marker`；删 `marker` 或拔卡立即回原厂，升级只需覆盖 TF 卡上的 `m0pro-ui` |
| 17. 不能把改好的 `update.bin` 直接开源分发 | 内含山灵原厂固件文件，存在版权与跨批次误刷风险 | 仓库仅分发原创二进制（Release `v0.26`）+ 纯本地补丁脚本 `tools/patch_update_bin.py`（核对公开 AOSP testkey 指纹 `b5cd4d0f...`、拒绝写入 `/Volumes/*`） |

---

## 四、曲库、封面、标签与编码

| 遇到的问题 | 真实根因 | 解决方案 |
|---|---|---|
| 18. 曲库只显示 128 首歌 | `M0_TF_MAX_TRACKS` / `M0_REAL_MAX_TRACKS` 硬编码 `128`，且多处边界仍写死 `M0_TRACK_COUNT (12)` | 上限提到 `4096`（全盘 `2,999` 首全量加载），音乐人/专辑上限同步从 `256` 提到 `4096` 并用 `8192` 槽临时哈希表 O(1) 去重 |
| 19. 冷启动扫卡 34.6 秒黑屏 | 每次开机递归全盘 `stat()` 且无进度屏 | 优先用 `de->d_type` 跳过重复 `stat()`，索引落盘 `/mnt/data/m0pro-lib.idx`（原子写 + `mtime` 校验）实现秒开，未命中缓存时先刷「正在扫卡...」提示屏 |
| 20. 只有第 1 首显示封面 | `switch_track()` / `open_now_playing()` 误调 `load_lyrics_for_active_track()` 漏了封面加载 | 统一改为 `load_active_track_assets()`，并补 1 槽 `preview_cover` 让选歌页封面随高亮曲实时切换 |
| 21. 封面解码库差异与崩溃风险 | `libjpeg.so.7` 没有 `jpeg_mem_src`；`libpng12.so.0` 没有 `png_set_longjmp_fn`；`-O2` + `setjmp` 容易被优化掉局部变量 | `dlopen` 按需加载原厂库；JPEG 走 `fmemopen` + `jpeg_stdio_src` 并核实 MIPS32 O32 结构体偏移；PNG 用 `(jmp_buf *)png`、`volatile` 行缓冲、防 `size_t` 溢出与透明黑底预乘 |
| 22. 进度条卡住不走 / 4 分钟强切歌 | 真机早期未知时长写死 `240s`；后置为 `0` 后需自己解析时长；初版 FLAC `STREAMINFO` 字节偏移错 1 字节 | 禁止 240s 截断（未知显示 `--:--`）；新增零堆 `m0_tag_read_duration_sec()`（修正 FLAC `si[13..17]`，支持 WAV `fmt/data` 与 MP3 `Xing/VBRI`/CBR） |
| 23. 列表乱序、快滚浮窗显示 `?`、左下角切不到音乐人/专辑 | 只按文件路径排序；`list_row_initial()` 漏处理真歌分组；点击左下角胶囊仍走旧 `!use_demo_catalog` 跳过逻辑 | 接入离线拼音表 `m0_pinyin_table.h`（`20,992 B` `.rodata`）实现英文+汉字拼音 A–Z 混排与日文假名五十音排序；修正 `m0_alpha_index_label()` 与胶囊点击分支 |
| 24. 滑动切歌先闪默认封面 | 播放页仅有单张 `real_cover`，拖动期间邻居封面尚未解码 | 新增 `swipe_prev_cover` / `swipe_next_cover`（`+98 KB`）1 帧预加载 1 张，旧封面快照复用 `tab_out_cover`（0 额外内存），切歌 0ms 提升邻居封面 |
| 25. 原厂固件无 `iconv`，GBK TXT 阅读器乱码 | 精简 Buildroot 缺 `gconv` 模块 | 离线生成紧凑 `m0_gbk_table.h`（`23,940×uint16_t = 46.8 KB` `.rodata`，`0 B` 进 `m0_ui`），按需解码单本 TXT |
| 26. 收藏状态被存档越界污染 | 旧 v1 存档 `favorites` 只分配 `12` 项，`memcpy` 越界写坏相邻歌单 | 扩容到 `4096` 并将存档头版本升至 `v2`，自动拒绝旧错位存档 |

---

## 五、性能、内存与画面细节

| 遇到的问题 | 真实根因 | 解决方案 |
|---|---|---|
| 27. `m0_ui` 核心内存吃紧（红线 `< 1.50 MB`） | `run_self_test.test_lib` 占 `1 MB` 静态死内存；全量存标题/艺术家数组膨胀 | 改为 `calloc/free` 按需分配（`.bss` 直降 **`1.00 MB`**），路径实时解析标题，5 张共享封面，最终核心内存 **`1,501,392 B (1.43 MB)`** |
| 28. 操作卡顿、不跟手（Fix 22） | 每帧浮点双线性缩放、`sqrtf` 圆角/光晕、`m0_color_lerp_oklab`、遍历 3,000 行、两次 ARGB→RGB565 转换、静止仍刷屏、同步写 TF 日志 | 预缩放 `240×240` 背景缓存（`memcpy`）、`m0_div255` 消除法、可见行夹紧 `<=7`、整数 `ui_blend_rgb`、单次 `fb565` 拷屏 + 哈希跳过脏帧、静止休眠 `m0_ui_needs_redraw()`、日志节流；M4 基准 `list_3k` **2.34×**、`theme_extract` **7.06×** |
| 29. 波浪进度条与弧线拖慢播放页（Fix 25 真机 `22.5 fps / 44ms`） | `m0_gfx_fill_wavy_track` 每像素 3 次牛顿迭代（约 19,200 次三角/开根号/帧）；`draw_scheme_e_overlay` 每帧 480 次 `sqrtf`；调光与 RGB565 分两遍 | 波浪条改 240 列查表 + 局部行带（M4 基准 2,000 次 **`141.709ms → 19.599ms`，7.23× 提速**）；弧线改 240 行静态 LUT；新增 `m0_gfx_dim_and_convert_rgb565` 单遍融合 |
| 30. 播放队列拉出卡顿、只显示占位图 | 打开队列时未按行加载真实封面，且滑入动画期间同时解码缩略图 | 加 7 槽 `52×52` LRU 缩略图缓存（每帧最多解 1 张、等动画落定再解），描边跳过内部空框、径向光晕去 `sqrtf`（M4 基准 **`0.253 ms/帧`**） |
| 31. 歌词页背景残影 / 红光叠加灼烧（Fix 24） | Fix 22 省去 `m0_gfx_clear()`，而歌词页 `np_vis=0` 不再盖满全屏封面 | `lyr_t > 0.001f` 时每帧清屏为 `th->surface`（30 帧灼烧测试先红 `r=158` 后绿） |
| 32. 快滚选歌封面不跟随刷新 | `preview_cover_timer` 每次滚动都重置为 `0.12s`，且 `update` 里 `if/else` 吞帧 | 改为非重置 `0.08s` 节流并把 `else` 改成 `if (timer <= 0)` |
| 33. 视觉瑕疵与动效打磨 | 转场早期封面撞标题；未收藏空心爱心上下弧画反；播放页标题遮封面；居中切歌文字脱节 | 封面先上抬再居中（`[Morph Check] 0 WARNING`）；重写统一 SDF 空心爱心；歌名移顶 + 方案 A 双大卡；滑动切歌文字与封面 1:1 同步（同音乐人保持静止） |

---

## 六、开源、国际化与在线演示

| 遇到的问题 | 真实根因 | 解决方案 |
|---|---|---|
| 34. 免费隧道不稳定（429 限流 / NXDOMAIN） | `cloudflared` 快速隧道与 `localhost.run` 不可靠 | 改为 GitHub Actions 编译 WebAssembly 部署到 GitHub Pages（`268 KB`，支持 `ib_ka` 7 首授权原创曲试听），并还原 Clash `argotunnel.com` 直连规则 |
| 35. 开源前需脱敏且避免侵权 | `Makefile` 与注释含本机路径，缺 `LICENSE` | 仅在开源副本脱敏路径、加 MIT 协议与 `.gitignore`、写 `README.md` / `FLASHING.md`、仅附纯程序生成封面截图 |
| 36. 4PDA 等国际用户看不懂中文界面 | `m0_ui.c` 内含 274 处中文 UI 文案 | 新增零内存 `m0_i18n.h` 的 `TR(zh, en)` 编译期宏，独立产出 `m0pro-ui-en`；目检 32 帧英文总览图修正 4 处超宽词（`Bluetooth→BT`、`Sleep Timer→Sleep`、`Theme→Bg`、`Add to Playlist→Playlists`），6 端编译零警告、`22/22` eval 全过 |

---

## 七、诚实说明：尚未完成 / 待验证项

1. **后台 pthread 封面解码线程**：目前封面解码仍在 UI 线程同步进行，快滚/切歌偶发 `159–174ms` 峰值；后续可单独加后台线程消掉顿挫。
2. **Fix 26 真机帧率对比**：已部署到 TF 卡，待下次插卡读取新 `m0pro-ui.log` 对比 Fix 25 基线（`22.3–22.7 fps / 43.4–44.4ms`）。
3. **纯原厂未改引导机器**：目前仅在已装 Rockbox 双系统引导的作者本机验证通过，纯原厂引导路径尚未复测。
4. **蓝牙控制与 4.4mm 平衡输出**：已完成只读摸底（`libbtctl.so` / `output_mode=2` 双 DAC），尚未接入 UI 底层。
5. **日文汉字排序**：无日语词库，纯假名按五十音排，日文汉字暂按中文拼音首字母归类。
