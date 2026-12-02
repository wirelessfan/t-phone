# BW U560 FreeRTOS MOD OTA 技术方案

适用产品为 U560 FreeRTOS 模组参考工程 `evbv1p3_mod`，覆盖 `t4modv2` 和 `t4modv4`。下文以 `t4modv4` 为构建示例，命令均在 `qos_kernel\bw_u560` 目录的 Windows CMD 中执行。

## 1. 升级流程

MOD 采用签名差分包升级。产品应用通过 SDK 接口发起升级，正常运行的 AP 将包写入 NOR Flash 的 OTA 区。重启后，CM3 引导程序按启动标志将包内的升级程序（Recovery，即 `updater.bin`）加载到 HyperRAM，由 Cortex-A7 执行。Recovery 逐个更新有变化的分区，最后重启进入正常系统。

| 阶段 | 执行方 | 完成条件 |
| --- | --- | --- |
| 制包 | 发布端 | 用已安装版本和目标版本的镜像生成差分包，用源版本对应的私钥签名，离线验包通过 |
| 接收 | 产品应用、AP OTA 组件 | 自有下载器或 SDK 在线客户端将完整包写入 OTA 区 |
| 切换启动 | AP、CM3 引导程序 | AP 验签并核对 Updater 和差分数据，写入主备启动标志，随后重启并加载 Recovery |
| 写入分区 | Recovery | 根据旧镜像合成新镜像，校验并暂存，擦写目标分区，回读校验通过 |
| 核验结果 | 新启动的产品应用 | 读取持久化升级结果，核对实际运行版本及业务功能 |

**掉电可续写，已写分区无法整体回滚。** 临时区只保存当前分区的新镜像。若前面的分区已写入，后续分区失败可能留下新旧版本组合，恢复正常启动模式也不保证业务可以启动。

## 2. NOR Flash 布局与容量

下图沿用 MiFi 参考方案的 16 MiB NOR 地址图。**图中的 `ap_rootfs` 在 MOD 中是保留区**，MOD 差分包的对应条目固定为空。实际升级目标及处理顺序如下表。

![16 MiB NOR Flash 地址参考图，MOD 中 ap_rootfs 地址段保留](./pics/nor_flash_layout_updated.png)

| 包头索引 | MOD 目标 | Flash 起始偏移 | 分区容量 | 制包输入 |
| --- | --- | --- | --- | --- |
| 0 | CM3 | `0x000F0000` | 64 KiB | `cm3_code.bin` |
| 1 | NVOTA | `0x00090000` | 128 KiB | `nv_ota.nvb` |
| 2 | PS | `0x00100000` | 4 MiB | `ps_image.bin` |
| 3 | PHY | `0x00500000` | 2 MiB | `phy_image.bin` |
| 4 | AP RootFS 槽位保留 | `0x00980000` | 1.5 MiB 保留区 | 条目全零，跳过 |
| 5 | AP Kernel | `0x00700000` | 2.5 MiB | `ap_kernel.bin` |
| 6、7 | 协议预留 | — | — | 条目全零，跳过 |

量产烧录清单 `download_apusb.xml` 使用 `nv.nvb`；差分包只取 `nv_ota.nvb`。若本次更新 NVOTA，Recovery 在所有镜像写完后擦除并核验 NVRW（`0x000B0000`）和 NVRW-bak（`0x000D0000`），两区各 128 KiB。Boot、NVRO 和末尾的 data 卷均不参与差分。

| OTA 区域 | 起始偏移 | 用途 |
| --- | --- | --- |
| 主启动标志 | `0x00B00000` | 独占一个 4 KiB 擦除扇区 |
| 备份启动标志 | `0x00B01000` | 独占下一个 4 KiB 扇区 |
| 签名差分包 | `0x00B02000` | 与临时镜像共享剩余的 `0x0047E000` 字节 |
| 当前分区临时镜像 | 包起点加包长向上对齐至 4 KiB 的值 | 结束位置须早于 data 卷起点 `0x00F80000` |

发布时须同时核算包长和临时镜像。对每个变更分区，`align_up(包长, 4096) + 60 + 临时镜像存储长度 ≤ 0x0047E000`。其中 60 字节为临时镜像元数据，PS 按 LZ4 压缩后的长度计，其余按新镜像原长计。各分区依次复用临时区。单个差分数据段另有 `0x003F0000` 字节上限。

## 3. 构建、制包与发布

### 3.1 构建具备 OTA 能力的源版本

默认构建关闭 AP OTA。设备通过自有下载器接收包时，只需开启 AP OTA。使用 SDK 在线客户端时，源版本还须开启 HTTP 和在线 OTA，并填写板级服务配置。

```bat
rem 自有下载器
build.bat -p evbv1p3_mod -m t4modv4 -DU560_ENABLE_OTA=ON

rem SDK 在线客户端
build.bat -p evbv1p3_mod -m t4modv4 -DU560_ENABLE_OTA=ON -DU560_ENABLE_HTTP=ON -DU560_ENABLE_OTA_HTTP=ON
```

构建参数不同会生成不同的输出目录。以构建末尾的 `Module image` 路径为准，按产品、模组型号和版本分别归档整个 `image` 目录。旧目录必须对应设备实际烧入的固件，包括同一次构建生成的 `updater.bin`。目标版本也应开启后续升级所需的功能。

### 3.2 生成并校验差分包

1. 准备同一产品、同一模组型号的源、目标镜像目录。目标 `apversion.txt` 的三段数字版本必须严格高于源版本。仅改变构建哈希后缀不构成升级。目标 `ps_version.txt` 提供发布用 CP 版本。
2. 在制包环境安装 Python 模块 `bsdiff4`。准备与源版本 `ota_public.pem` 配对的 P-256 私钥。量产公钥应在构建产品 AP 和 Recovery 前配置到 `Projects/t4mod/<产品>/ota_public.pem`，私钥由发布端保管。
3. 执行以下命令，将示例路径替换为实际归档目录与私钥位置。

```bat
python tools\gen_diff_ota.py --old D:\images\old --new D:\images\new --priv-key D:\keys\ota.pem --out D:\images\release\update.bin
python tools\gen_diff_ota.py --old D:\images\old --new D:\images\new --verify D:\images\release\update.bin
```

制包工具比较五个目标文件，仅为变化项生成 BSDIFF40 补丁，并用旧镜像试算、逐字节对照新镜像。工具默认取**源版本**的 `updater.bin` 和验签公钥，因为当前设备的 AP 已固化该 Updater 的 SHA-256。输出包括升级包及同目录的 `version.txt`。发布服务应按实际源固件和型号分发，包头只存目标 AP 版本，未记录模组型号或旧镜像哈希。

### 3.3 包格式与校验

包依次存放固定 668 字节的小端包头、各变更分区的差分数据、16 字节对齐的 Updater 和 64 字节签名。包内偏移以包头起点为零，写入启动标志的 `updater_addr` 才是 NOR 偏移。

| 内容 | 校验规则 |
| --- | --- |
| 包头 | 沿用协议标识 `BLUEWAVEMIFIOTA`。差分类型为 1。计算 CRC32 时将 `header_crc` 清零，计算签名时保留已填写的 CRC |
| 八个分区条目 | 每项含包内偏移、差分长度、旧镜像长度、差分 SHA-256、新镜像 SHA-256。无变化或保留项由制包工具填零 |
| 签名 | AP 和 Recovery 均要求 `sign_enable = 1`。对完整包头执行 ECDSA P-256 / SHA-256 验签，签名编码为 `r(32) ∥ s(32)` |
| Updater 与差分数据 | AP 从 Flash 回读 Updater，与已安装 AP 固化的摘要比对，并逐项校验差分摘要；Recovery 对每个新镜像及目标分区回读数据再次校验 |

## 4. 设备端接入

### 4.1 自有下载器

产品应用包含 `u560_mod.h`，由同一任务按下列顺序调用。每步检查返回值，遇错停止；一轮传输中只允许一个写入方访问 OTA 区。

| 顺序 | 公共接口 | 调用约定 |
| --- | --- | --- |
| 1 | `u560_ota_begin(size)` | 传入完整包的字节数，按扇区擦除包存储区 |
| 2 | `u560_ota_write(offset, data, size)` | 以包起点为零连续分块写入，应用累计偏移并核对最终长度 |
| 3 | `u560_ota_verify(size)` | 从 Flash 回读检查包长、目标版本、包头、签名、Updater 和各差分数据 |
| 4 | `u560_ota_install()` | 再次校验，写入主备启动标志并安排重启。可事先用 `u560_ota_before_reboot(hook)` 注册业务收尾回调 |

### 4.2 SDK 在线升级

在 `Projects/t4mod/evbv1p3_mod/board_config.h` 中配置 `U560_BOARD_OTA_SERVER`（完整查询地址）、`U560_BOARD_OTA_API_KEY` 和 `U560_BOARD_OTA_DEVICE_ID`。参考板这三项默认为空。HTTPS 服务还需在 HTTP 组件中配置对应的受信 CA。

1. 网络就绪后调用 `u560_ota_check()`。返回 0 表示查询任务已启动。客户端发送 `model=AP_PRODUCT_NAME`、`version=AP_VERSION` 和 `supported_firmware_types=incremental`；已设置设备标识或密钥时还发送 `mac` 或 `api_key`。
2. 等待查询结束。组件状态可通过 `mifi_ota_http_get_state()` 查看，查询结果缓存在 `ota_http_get_last_update_info()`。服务端通过 `update` 表示有无更新，有更新时返回 `latest_version`、`firmware_type`（`incremental` 或 `diff`）及 `firmware_url`。启用 `integrity_verification_enabled` 时还须返回整包 `sha256`，供客户端下载时核验。默认查询型号取产品名，同一产品名用于多个模组型号时，发布服务须另据设备映射选包。
3. 有适用的差分包时调用 `u560_ota_download()`。返回 0 表示已启动后台任务。该任务流式写包、验包并自动安装。下载进度是内存状态，重启后的结果从启动标志读取。

## 5. 掉电恢复与结果判定

启动标志记录 `mode`、Updater 地址和长度、当前分区、分区阶段、升级结果、失败原因及进入 Recovery 的次数。AP 和 Recovery 先写主区并回读，再写备区并回读。配套 Boot 负责在主区擦写中断时依据有效备份恢复启动状态；模组 SDK 中 Boot 随型号底包交付，此行为需用配套 Boot 在板上验收。

| 最近持久化的阶段 | 掉电后再次启动的处理 |
| --- | --- |
| 接收包中，尚未设置 OTA 模式 | 正常启动，应用从 `begin` 重新接收完整包 |
| 已设 OTA，尚未开始分区 | Boot 加载 Updater，Recovery 重新验包，从首个变化分区开始 |
| `UPGRADING_START` | 当前目标尚未擦除，从旧镜像重新应用差分，校验新镜像，再写入并核验临时区 |
| `UPGRADING_SAVE` | 当前目标可能已被部分擦写。读取、校验临时区的新镜像，重新擦写目标并回读。临时副本损坏则记录失败 |
| `DONE` | 当前分区已通过回读 SHA-256，从下一变化分区继续 |
| `NV_DATA_ERASING` | 继续清理两块运行时 NV。该恢复分支先于普通分区重试计数执行 |

普通分区流程每次进入 Recovery 先递增计数，达到 **5** 时记录 `OTA_FAIL_RECOVERY_RETRY_EXCEEDED` 并退出。明确的验签、差分、临时副本或 Flash 擦写错误会尝试写入 `FAILED`、失败原因及正常启动模式，随后请求重启。标志写入本身失败时，诊断以最后成功落盘的状态和 Recovery 日志为准。

正常系统用 `u560_ota_result(&state, &cause)` 读取结果，主标志读取失败或标识无效时回读备区。接口返回 0 表示读到有效记录。状态值 0 为未知，1 为 `PENDING_SUCCESS`，2 为 `CONFIRMED_SUCCESS`，3 为失败。**当前 Recovery 成功终点是 1**；该查询接口只读，参考 MOD 工程未实现自动将 1 写为 2 的流程。验收时还应核对实际 AP、CP 版本和业务启动情况。

## 6. 验收用例

| 测试场景 | 预期结果 |
| --- | --- |
| 同型号，从归档源固件升级到更高版本 | 离线验包通过；设备只处理变化项，重启后实际版本正确，`state=1`、`cause=0` |
| 目标三段版本相同或更低 | 制包工具及 AP 的版本准入检查拒绝该版本 |
| 签名错误、Updater 与源版本不符、差分数据损坏 | AP 校验失败，安装流程在设置 OTA 模式前停止 |
| 分别在下载、生成临时副本和目标写入期间断电 | 依次验证整包重收、从旧镜像重新合成、从已校验副本重写三条路径 |
| 在主启动标志擦除后断电，备区有效 | 验证配套 Boot 恢复主标志并按已保存阶段启动 |
| 更新包含 NVOTA，在两块运行时 NV 清理期间断电 | 恢复后完成两区清理，记录待确认成功，再验证设备注册和拨号 |
| 后续分区出现错误或普通流程第 5 次进入 Recovery | 检查失败原因和已写分区的实际版本；需要整机恢复时使用对应型号的完整烧录镜像 |

