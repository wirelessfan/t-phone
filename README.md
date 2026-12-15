# U560 FreeRTOS 模组 SDK 快速入门

本 SDK 提供 U560 t4modv2 和 t4modv4 模组的 FreeRTOS 参考工程。开发者可基于 `evbv1p3_mod` 构建 AP 和 Recovery 固件，使用对应型号的 CP、PHY、Boot 和 NV 配套文件，并在产品工程中配置板级外设、接入主机 AT 协议和定制蜂窝拨号流程。

## 构建环境

在 Windows 命令提示符（CMD）中进入 SDK 根目录，即 `build.bat` 所在目录。安装 Python 3.10 或更高版本、CMake 3.18 或更高版本，并将 `python` 和 `cmake` 加入 `PATH`。ARM GCC 和 GNU Make 随 SDK 提供，构建脚本会自动配置工具链路径。

```bat
python --version
cmake --version
tools\gnu_gcc\arm_gcc\mingw\bin\arm-none-eabi-gcc.exe --version
tools\gnu_gcc\arm_gcc\mingw\bin\mingw32-make.exe --version
```

SDK 路径含有空格或非 ASCII 字符时，构建脚本会在临时目录创建目录联接。此时请将 `TEMP` 设为不含空格的 ASCII 路径。构建产物仍保存在 SDK 的 `build/` 目录中。

## 构建与烧录

直接运行 `build.bat` 默认构建 `evbv1p3_mod` 工程的 `t4modv4` 镜像。`-p` 指定产品工程，`-m` 指定模组型号。

| 模组型号 | 构建命令 | 镜像目录 |
| --- | --- | --- |
| t4modv4 | `build.bat` | `build/evbv1p3_mod-t4modv4/image/` |
| t4modv2 | `build.bat -p evbv1p3_mod -m t4modv2` | `build/evbv1p3_mod/image/` |

构建脚本按 `-m` 指定的型号直接读取 `cpbin/u560v2_<型号>_ap_image.zip`。烧录时，在下载工具中选择目标型号镜像目录下的 `download_apusb.xml`。同一目录中的 `ap_kernel.bin` 为 AP 下载镜像，`updater.bin` 为 OTA 升级程序。

| 清理命令 | 作用范围 |
| --- | --- |
| `build.bat clean` | 删除整个 `build/` 目录，包括所有型号的镜像、缓存和日志。 |
| `build.bat clean -p evbv1p3_mod -m t4modv4` | 删除指定产品和型号的所有构建配置。附加构建时使用的完整 `-D` 参数组合，可仅清理该配置。 |

### SDK 目录

| 路径 | 用途 |
| --- | --- |
| `Projects/t4mod/evbv1p3_mod/` | 参考产品的应用入口、板级配置和 OTA 验签公钥 |
| `Projects/t4mod/common/`、`Projects/t4mod/cmake/` | AP 启动代码、FreeRTOS 配置、链接布局和构建规则 |
| `Platform/interface/include/` | 模组 SDK 的公共 C API |
| `Platform/` | 芯片驱动、平台组件、网络协议栈和操作系统 |
| `recovery/`、`cpbin/` | Recovery 工程和按型号配套的固件底包 |
| `CMake/`、`tools/` | 工具链配置、镜像打包、内存布局检查和差分升级工具 |

## AP 下载镜像头

`ap_kernel.bin` 由 32 字节小端引导头和 AP 正文组成。打包时，构建脚本校验引导头、正文、复位向量和末尾填充。

| 文件偏移 | 内容 |
| --- | --- |
| `0x00–0x03` | 正文长度，等于 `rtos.bin` 长度向上对齐到 16 字节，不含头 |
| `0x04–0x07` | 上述 32 位长度的按位取反 |
| `0x08–0x1F` | 全零 |
| `0x20` 起 | `rtos.bin` 原始正文，末尾按需补零。首条 ARM 复位指令在此处 |

## 平台组件与接口

| 目录或模块 | 在 MOD SDK 中的职责 |
| --- | --- |
| `bw_cp_services`、`bw_diag` | CP 通信与断言记录、AP 崩溃记录及本地诊断 |
| `bw_memory` | 堆分配、内存复制、数据面缓冲区及其预算 |
| `bw_power` | AP 睡眠控制、Tickless 计时与唤醒统计 |
| `bw_runtime` | Cortex-A7 运行环境、低电开机保护、电池监测与关机充电 |
| `bw_sys_monitor` | 监测各处理器核心的心跳，并按恢复策略请求复位 |
| `bw_at_broker` | AP 到 CP 的 AT 请求串行化 |
| `bw_network_services` | 提供 lwIP 网络服务、注册网卡及选择默认网卡，供蜂窝、USB 和可选以太网使用。蜂窝拨号可通过产品入口定制 |
| `bw_uart_at` | 处理 USB AT 和 AP DIAG AT，支持本地命令及 CP 命令透传 |
| `bw_usb` | USB 复合设备，默认提供 RNDIS、AT、CP_LOG 和 AP_DIAG，支持 USB 日志通道和 SDIO 诊断转发 |
| `bw_cli`、`bw_http`、`bw_ota`、`bw_mini_printf` | 命令行、HTTP 客户端、OTA 和 AP / Recovery 共用的格式化输出 |
| `bw_lfs` | NOR LittleFS 适配 |

AP 和 Recovery 使用原生 FreeRTOS，Cortex-A7 内核、GIC 和缓存访问接口位于 `Platform/Driver/CMSIS/Core_AR`。运行时间统计使用 32 kHz RTC。网络默认参数位于 `Platform/Components/bw_network_services/inc/mod_network_config.h`。

### 串口与诊断

参考板的 UART3 默认为 **2,000,000 bit/s、8N1、无流控**。启动后，在串口终端输入 `version` 或 `uptime` 并回车，可查看版本或运行时间。输入 `help` 可查看命令列表，`ifconfig` 和 `ping` 可用于检查网络。

使用 bwDiag 时，打开 AP Diag 并启用 **CLI over AP Diag**，即可在 CLI 窗口执行相同命令。若产品协议需要独占 UART3，请在 `board_config.h` 中将 `U560_BOARD_UART3_LOG_ENABLE` 设为 `0` 并重新构建。此配置关闭 UART3 启动提示、日志和 CLI 接收任务，仍可使用 AP Diag 和 `u560_uart_write`。

`mdm_chanctl status` 可查看控制通道握手与收发统计，`pool` 查看共享池占用，`send` / `sendhex` / `rx` 用于显式调试（ch3 发送自动捕包），详见 [mdm_chanctl 调试命令](docs/mdm_chanctl_cli.md)。

### USB 接口

两个型号默认均使用 RNDIS 网桥配置。设备枚举后提供以下五个接口，端点方向以主机为准。

| 功能 | USB 接口号 | 端点地址 | 用途 |
| --- | --- | --- | --- |
| RNDIS | MI_00、MI_01 | 中断 IN `0x81`，bulk IN `0x82`、OUT `0x03` | 蜂窝网卡的控制和数据 |
| AP_DIAG | MI_02 | bulk IN `0x88`、OUT `0x09` | AP 诊断协议 |
| AT | MI_03 | bulk IN `0x8B`、OUT `0x0C` | 厂商主机 AT 命令及应答 |
| CP_LOG | MI_04 | bulk IN `0x85`、OUT `0x06` | CP 日志工具命令及日志回传 |

当前配置提供上述四项 USB 功能。大容量存储（MSC）仅保留适配代码，尚无可用的构建开关。

## AP 工程功能开关

在构建命令中添加 `-D选项=ON` 或 `-D选项=OFF` 可覆盖 `Projects/t4mod/CMakeLists.txt` 中的默认值。每组参数都会生成独立的构建目录，可在该目录的 `application/CMakeCache.txt` 中查看选项设置。

| 功能 | CMake 选项 | 默认值与作用 |
| --- | --- | --- |
| USB | `U560_ENABLE_USB` | ON。关闭后 AP 跳过 USB 初始化，RNDIS、USB AT、CP_LOG 和 AP_DIAG 均停止。UART3 可以单独使用。 |
| Modem 控制面 | `U560_ENABLE_CONTROL_PLANE` | ON。控制 AT broker、CP 监控和 CP 异常日志保存。 |
| USB AT 处理 | `U560_ENABLE_UART_AT` | ON。依赖 USB 和 Modem 控制面。本地处理 `AT+REBOOT`、`AT+RESET` 和 `AT^CPLOGLEVEL`，其余 AT 命令交给 CP。AP DIAG 共用该处理器。 |
| 蜂窝数据面 | `U560_NETWORK_5GNET` | ON。控制蜂窝 virtio-net 接口。参考拨号任务同时需要控制面和蜂窝数据面。 |
| AMP 控制通道 | `U560_ENABLE_AMP` | ON。控制 AMP 消息服务、CP MAIN 扩展内存授权和 AP Diag 到 CP 的诊断转发。蜂窝 virtio-net 使用独立的数据通道。 |
| AP 休眠 | `U560_ENABLE_SLEEP` | ON。控制低功耗初始化和 FreeRTOS tickless idle。关闭后使用周期 tick，控制面仍可使用 SYS 通信。 |
| AP OTA | `U560_ENABLE_OTA` | OFF。开启后提供 AP 侧升级包写入、验签和安装接口，可配合自有下载器使用。 |
| HTTP 客户端 | `U560_ENABLE_HTTP` | OFF。开启后编译 `bw_http` 客户端并生成 HTTP CA 证书。 |
| 在线 OTA | `U560_ENABLE_OTA_HTTP` | OFF。同时开启 AP OTA、HTTP 客户端和此项后，可调用 `u560_ota_check` 和 `u560_ota_download`。若只开启前两项，这两个接口返回 `-1`。 |
| AP 崩溃存储 | `U560_ENABLE_AP_CRASH_STORE` | ON。控制 AP 异常报告在 data 分区的持久化。启用控制面时，CP 异常日志仍可独立保存。 |
| CLI | `U560_ENABLE_CLI` | ON。映射到 C 宏 `ENABLE_U560_CLI`。OFF 时跳过 `cli_app_start()`，UART3 不启动命令接收任务，AP Diag 对 CLI 请求返回关闭提示。UART3 日志和 AP Diag 日志仍按各自配置输出。 |
| 外设 | `U560_ENABLE_SDIO`、`U560_ENABLE_ETHERNET`、`U560_ENABLE_LCD` | 均为 OFF，分别选择 SDIO、以太网和 SPI LCD 驱动。 |
| 以太网 PHY | `CONFIG_ETH_POLLING_EN` | 以太网驱动启用后生效，默认轮询链路状态。 |
| 网络诊断 | `U560_VIRTIO_INIT_LOG`、`U560_NET_PATH_DIAG_ENABLE` | 均为 OFF，分别控制 virtio 初始化日志和网络路径计数。 |
| Fast NAT | `U560_FAST_NAT_DEFAULT_ENABLE`、`U560_FAST_NAT_FORWARD_ENABLE` | 均为 ON，分别控制启动时启用和直接转发。 |
| RNDIS 发送 | `U560_USB_RNDIS_TX_LATE_SEAL_ENABLE`、`U560_USB_RNDIS_TX_BATCH_PUBLISH_ENABLE`、`U560_USB_RNDIS_TX_ACK_QUEUE_ENABLE`、`U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE` | 均为 ON，分别控制追加聚合帧、批量提交、TCP ACK 优先队列和 ACK 合并。 |
| RNDIS 接收 | `U560_USB_RNDIS_RX_CP_BATCH_KICK_ENABLE` | ON，按接收聚合批次通知 CP。 |
| 浅睡眠 | `U560_ENABLE_LIGHT_SLEEP_CLOCK_GATING`、`U560_ENABLE_LIGHT_SLEEP_CM3`、`U560_ARCH_COUNTER_CONTINUOUS_IN_LIGHT_SLEEP` | 依次为 ON、OFF、OFF。最后一项适用于已验证架构计数器在浅睡眠期间连续计数的板型。 |

以下命令分别演示关闭 t4modv4 的 CLI，以及为 t4modv2 同时启用三个可选外设。

```bat
build.bat -p evbv1p3_mod -m t4modv4 -DU560_ENABLE_CLI=OFF
build.bat -p evbv1p3_mod -m t4modv2 -DU560_ENABLE_SDIO=ON -DU560_ENABLE_ETHERNET=ON -DU560_ENABLE_LCD=ON
```

产品的 `board_config.h` 定义 UART 波特率、日志、启动提示和 APN，`features.cmake` 提供板级电池管理配置。使用预编译库时，库的编译配置须与所选功能一致。

## 文件系统和升级

### 数据分区

启用 CLI 后，使用 `ls /` 查看挂载点，使用 `cd /data` 进入 LittleFS 数据分区。`df` 查看容量，`ls` 和 `stat` 查看文件信息，`cat` 和 `hexdump` 读取文件内容。`echo hello > sample.txt` 写入文本，`>>` 追加文本，`cp -n` 复制文件并保留已有的同名目标文件。

data 分区起始地址为 `0x00F80000`，容量为 512 KiB。首次挂载时，仅当文件系统报告损坏且整卷已擦除，系统才会自动格式化。已有数据的损坏卷会保留。标准下载配置保留 `0x00980000–0x00AFFFFF`，OTA 暂存区从 `0x00B00000` 开始。

崩溃记录保存在 data 卷内。AP 在异常后的下一次启动时写入 `/ap_crash/ap_crash.txt` 和 `/ap_crash/logInfo.txt`。CP 的 PS、PHY 日志及断言原因保存在 `/cp_assert/0` 至 `/cp_assert/3` 四个轮转目录中。

### OTA 升级

默认构建关闭 AP OTA、HTTP 客户端和在线 OTA。使用 SDK 的本地升级接口时，只需开启 `U560_ENABLE_OTA`。要在 t4modv4 上使用 SDK 的在线升级流程，请同时开启三项。

```bat
build.bat -p evbv1p3_mod -m t4modv4 -DU560_ENABLE_OTA=ON -DU560_ENABLE_HTTP=ON -DU560_ENABLE_OTA_HTTP=ON
```

产品应用可使用编译宏 `ENABLE_U560_OTA` 和 `ENABLE_U560_HTTP`（取值为 0 或 1）按配置调用接口。启用 HTTP 后，可包含 `bw_http_client.h` 使用 SDK 客户端。三个开关仅作用于 AP。默认构建仍会生成 Recovery，并在镜像目录提供 `updater.bin` 和 `ota_public.pem`，供主机脚本制作和校验差分包。

本地升级由同一任务依次调用 `u560_ota_begin`、`u560_ota_write`、`u560_ota_verify` 和 `u560_ota_install`。按偏移连续写入完整包。可预先通过 `u560_ota_before_reboot` 注册重启前的业务收尾回调。设备重启后，通过 `u560_ota_result` 读取状态和失败原因。状态值 0 表示未知，1 表示成功待确认，2 表示已确认成功，3 表示失败。

参考板的 OTA 服务地址默认为空。启用在线更新时，请在板级配置中填写服务地址、API 密钥和设备标识，并在 HTTP 组件中配置服务端对应的受信 CA。应用可调用 `u560_ota_check` 检查更新，再调用 `u560_ota_download` 下载升级包。

制作差分包前，请安装 Python 模块 `bsdiff4`，并准备同一产品和分区布局的旧、新镜像目录。新镜像的 AP 版本必须高于旧版本。将以下命令中的路径替换为实际路径。

```bat
python -m pip install bsdiff4
python tools\gen_diff_ota.py --old D:\images\old --new D:\images\new --priv-key D:\keys\ota.pem --out D:\images\update.bin
python tools\gen_diff_ota.py --old D:\images\old --new D:\images\new --verify D:\images\update.bin
```

制包和验包工具从镜像目录中的 `apversion.txt` 读取 AP 版本号。制包使用**已安装版本**的 `updater.bin`。工具默认读取旧镜像目录中的 `ota_public.pem`，制包时检查它与签名私钥是否配对，验包时用它验证签名。设备安装前会验证包签名，并将 updater 的 SHA-256 与已安装 AP 中保存的摘要进行比对。

## 厂商接入

1. 将 `Projects/t4mod/evbv1p3_mod/` 复制到 `Projects/t4mod/<产品名>/`，在构建命令中使用 `-p <产品名>` 选择新工程。
2. 在 `board_config.h` 设置 UART、USB VID/PID、USB 描述字符串和 APN，在 `board_init.c` 配置板级电源、引脚及外设。构建时通过 `-m` 选择与目标板匹配的模组底包。
3. 在 `user_entry.c` 的 `t4mod_product_user_entry()` 中启动产品服务。该入口在平台初始化后的任务上下文中执行，创建业务任务后即可返回。应用包含 `u560_mod.h`，通过 `u560_interface` 获取公共接口。

新增业务源文件时，在产品的 `product.cmake` 中登记，例如将 `services/vendor_service.c` 加入应用目标。

```cmake
list(APPEND T4MOD_PRODUCT_APP_SOURCES ${T4MOD_PRODUCT_DIR}/services/vendor_service.c)
```

| 接入项 | 接口与使用约定 |
| --- | --- |
| 主机 UART | 用 `u560_uart_on_rx` 注册接收中断通知，在任务中调用 `u560_uart_read`、`u560_uart_write`。由单个任务串行收发。写入的数据按原字节发送。 |
| 主机 USB AT | 默认由 `bw_uart_at` 收发。产品自定义协议时，设置 `-DU560_ENABLE_UART_AT=OFF`，再用 `u560_usb_session`、`u560_usb_read`、`u560_usb_write` 收发。单次发送 1～512 字节，返回 0 表示忙，负值表示错误。 |
| CP AT 命令 | 产品应用可用 `u560_at_command` 提交命令，超时单位为毫秒。用 `u560_at_on_urc` 接收异步通知，回调中仅复制所需数据。 |
| FreeRTOS 任务 | 包含 `FreeRTOS.h` 和 `task.h`，用 `xTaskCreate` 创建任务。栈深度以 `StackType_t` 元素计，毫秒延时可使用 `vTaskDelay(pdMS_TO_TICKS(ms))`。 |
| 日志和文件 | 日志默认等级为 INFO。用 `u560_log_set` 调整等级、`u560_log_save` 保存配置，消费任务可用 `u560_log_read` 读取日志、`u560_log_dropped` 查询丢弃数。用 `u560_data_read`、`u560_data_write` 读写 data 卷上的小文件，返回字节数或负错误码。 |
| GPIO 和可选外设 | 用 `u560_gpio_config`、`u560_gpio_read`、`u560_gpio_write` 操作已分配的引脚。SDIO 支持 CMD52 字节访问，以太网支持网卡地址配置，SPI LCD 支持矩形刷新。调用前完成板级电源和引脚配置，同一驱动由应用串行访问。未启用的可选驱动返回 `-2`。 |

参考产品的 `user_entry.c` 提供蜂窝自动拨号示例。任务仅在正常模式下启动。SIM 就绪并完成 LTE 或 5G 注册后，任务为 CID 1 建立 `IPV4V6` 上下文，将网络实际分配的地址应用到蜂窝网卡。可用 `ifconfig` 查看结果，拨号失败时可查看 MODEM 日志。`U560_BOARD_PDP_APN` 默认为空，使用 SIM 签约的默认 APN。使用专网 SIM 时，请填写运营商指定的 APN。

## 注意事项

- **电池供电启动。** 参考模组使用电池时，开机可能停在充电态。若 UART3 显示 `Power-off charge: hold POWER to restart in normal mode`，请长按 POWER 键约 1.5 秒。AP 会通过 SYS 通道请求 CM3 正常重启。重启后，CM3 日志应显示 `poweron_type is 0`，随后按正常流程启动 PS/PHY 和 USB。正常开机时无需按键。
- **量产烧录。** `download_apusb.xml` 包含 NV 下载步骤。量产前，请在目标板验证 NV 备份、恢复和校准数据保留流程。为每台设备分配独立的 USB 序列号，并用产品的 VID/PID 验证 Windows 驱动绑定。
- **OTA 签名。** 首次量产前，请将产品目录中的 `ota_public.pem` 替换为产品专用的 P-256 公钥，并重新构建 AP 和 Recovery。配对私钥由签名方单独保管。更换密钥或分区布局时，请验证已部署设备的升级路径。
