# Shanling M0 Pro 安装与刷入指引（纯本地补丁方案）

本文说明如何安全地把 **`m0pro-ui`** 装到你自己的 Shanling M0 Pro 上。本仓库**不分发**任何原厂固件文件（`system.ubi` / `update.bin`），也不分发签名私钥，请全部使用你自己机器的备份或官方固件在本地生成。

> **安全红线（动手前必看）**
> 1. **先备份再操作**：在 TF 卡根目录放一个空文件 `create_backup.txt`，开机一次，把生成的 `mtd0..mtd6` 备份全部拷到电脑保存。**`bt_mac` 和 `user_id` 每台机器唯一，丢失无法恢复。**
> 2. **绝不修改**：`uboot`（`mtd0`）、`bt_mac`（`mtd1`）、`user_id`（`mtd2`）、`kernel`（`mtd3`）、`recovery`（`mtd4`）。本方案只修改 `rootfs`（`system.ubi`）里的 `/etc/init.d/S90play` 这一份启动脚本，**原厂 `/usr/bin/shanling-play` 完整保留**。
> 3. **测试范围说明**：作者本人机器（已刷 Rockbox 双系统引导）已实测正常运行；**纯原厂未改引导的机器暂未真机复测**，请谨慎尝试并欢迎反馈。

---

## 一、如果你已经装过 `S90play` 启动开关（日常升级，免刷机）

以后每次升级，**永远不需要重新刷机**：

1. 去 [Releases](https://github.com/ibka512/m0pro-ui-sim/releases) 下载最新 `m0pro-ui` 和 `SHA256SUMS.txt`（或 `m0pro-ui-v0.26-tf-bundle.zip`）。
2. 先备份 TF 卡上现有的 `m0pro-ui` 和 `m0pro-ui.log`。
3. 用新的 `m0pro-ui` 覆盖 TF 卡根目录同名文件，**不要动 `m0pro-ui.marker`**。
4. 核对 SHA-256 一致后安全弹出 TF 卡，插回 M0 Pro 开机即可。

**回退原厂界面**：删掉 TF 卡上的 `m0pro-ui.marker`（或直接拔卡重启）。

---

## 二、首次安装启动开关（在本地自制补丁包）

### 第 1 步：准备材料（全部自备）
- 你自己从山灵官网下载的 M0 Pro 官方 `update.bin`（或兼容包）。
- 一台 Linux 环境（或虚拟机），装有 `mtd-utils`（提供 `mkfs.ubifs`）和 `openssl`、`python3`。
- 公开的 Android AOSP `testkey.pk8` 与 `testkey.x509.pem`（2016–2044 版，`x509` 证书 SHA-256 应为 `b5cd4d0f95d7c280442ac03c10da5172b0ffeb5066b6f5e824e8256518493e2f`）。

### 第 2 步：在 `rootfs` 中加入 TF 卡开关脚本
将官方包里的 `system.ubi` 解出到 `rootfs_mod/`（保留权限、属主与符号链接），**只替换 `/etc/init.d/S90play`**（完整示例见 Release 包内的 `S90play.route-a.sample`）：

```sh
elif [ -f /mnt/mmc/m0pro-ui.marker ] && [ -x /mnt/mmc/m0pro-ui ]; then
    /mnt/mmc/m0pro-ui &
    sleep 1
    nice -n -10 /usr/bin/hciplayer -ao alsa &
else
    /usr/bin/shanling-play &
fi
```

### 第 3 步：重建 `system_mod.ubi`
在 Linux 下执行（参数匹配原厂 UBIFS 几何参数）：

```bash
mkfs.ubifs -m 2048 -e 126976 -c 720 -x lzo -r rootfs_mod -o system_mod.ubi
```

### 第 4 步：使用本仓库脚本打包并校验
先跑一次纯校验（不生成文件）：

```bash
python3 tools/patch_update_bin.py --ref /path/to/stock_update.bin --ubi system_mod.ubi
```

确认输出 `[DRY-RUN PASS]` 且 `MANIFEST.MF match : True` 后，再签名输出新的刷机包：

```bash
python3 tools/patch_update_bin.py \
    --ref /path/to/stock_update.bin \
    --ubi system_mod.ubi \
    --pk8 /path/to/testkey.pk8 \
    --x509 /path/to/testkey.x509.pem \
    --out ./update_m0pro_ui.bin
```

> 脚本内置保护：拒绝直接写入 `/Volumes/*`，防止误覆盖 TF 卡。

### 第 5 步：放入 TF 卡并完成一次启动开关刷入
1. 解压 [Releases](https://github.com/ibka512/m0pro-ui-sim/releases) 里的 `m0pro-ui-v0.26-tf-bundle.zip`，把 `m0pro-ui` 和空文件 `m0pro-ui.marker` 放到 TF 卡根目录。
2. 刷入上一步生成的 `update_m0pro_ui.bin`（电量保持充足）。
   - **纯原厂引导用户**：使用系统设置里的本地升级流程（暂未在纯原厂未改引导机器上复测）。
   - **已装 Rockbox 双系统引导的用户**：注意原版 Rockbox bootloader 未处理原厂 OTA 重启标记（`0x1a1a`），`tools/m0pro-bl-recovery.patch` 给出了对应的 3 处最小补丁，仅限熟悉交叉编译 bootloader 的进阶玩家参考，切勿盲刷 `mtd0`。
3. 刷完开机后，只要 TF 卡里有 `m0pro-ui` + `m0pro-ui.marker` 就会进入自定义界面；删掉 `m0pro-ui.marker` 即回原厂。

---

## 常见问题

- **Q：画面卡住或不想用了怎么救？**
  把 TF 卡拔出来插电脑，**删除根目录的 `m0pro-ui.marker`**，插回重启就回到原厂 `shanling-play`；原厂程序从未被覆盖。
- **Q：以后作者发新版本要重刷 `update.bin` 吗？**
  不用。只需覆盖 TF 卡上的 `m0pro-ui`。
- **Q：能不能直接给我发改好的 `update.bin`？**
  不能，里面包含山灵原厂固件文件，为了版权与安全，本仓库只提供开源代码、TF 卡运行包和本地补丁脚本。
