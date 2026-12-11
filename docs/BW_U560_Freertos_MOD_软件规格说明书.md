# BW U560 FreeRTOS MOD 软件规格说明书

| 项目 | 说明 |
| --- | --- |
| 适用产品 | U560 通信模组，参考工程 `evbv1p3_mod`，模组型号 `t4modv2`、`t4modv4` |
| 软件范围 | AP 侧 FreeRTOS、与 Modem 和 CM3 的通信、产品Type-C 接口及 Recovery 升级流程 |
| 文档版本 | V1.2，2026-12-02 |

## 1. U560 MOD硬件架构概述

U560L 是一款支持 5G RedCap 和 4G CAT4 的多模芯片组，支持 5G SA 组网，并具备 4G 退避能力。U560 MOD 以该芯片组为核心，通过 USB、UART 等接口与主机连接，可用于边缘网关、远程监控和工业连接。

### 1.1 硬件架构图

![U560 MOD Hardware Architecture](./pics/u560-mod-hardware.svg)

U560L 内部集成 AP、CM3、CP、射频模块以及 USB、UART、SDIO、SIM、以太网、QSPI 和电源管理接口。AP（Cortex-A7）运行 FreeRTOS 和产品业务，CP 的两个 Cortex-R8 核分别运行 PS 和 PHY，CM3 负责引导和系统控制。

芯片外围可连接 PMIC、充电器、电池、SIM 卡、SD 卡、LED、按键和射频前端。图中 **Wi-Fi、Ethernet PHY 和 LCD 的器件框及连线均为虚线**，表示板级可选外设，分别通过 SDIO、RGMII 和 QSPI 引脚接入。

### 1.2 主要特性

- **多模通信**　支持 5G RedCap、5G SA 组网和 LTE CAT4，并具备 4G 退避能力。
- **频段覆盖**　支持中国大陆主流 LTE 与 NR 频段，可根据产品需求进行区域化配置。
- **数据传输**　支持蜂窝网络上行和下行数据传输，可通过 USB RNDIS 为主机提供网络连接。
- **环境适应**　支持宽温和低功耗运行，适用于工业连接场景。
- **接口能力**　支持 USB、RGMII、UART、SDIO、USIM、I2C、QSPI、PCM/I2S 等接口。
- **存储扩展**　集成 SiP 存储，可按板级设计扩展外部存储。
- **远程更新**　可通过 OTA 更新固件，便于设备维护和版本管理。

### 1.3 关键规格

#### 1.3.1 频段信息

| 网络制式 | 频段 | 说明 |
| --- | --- | --- |
| LTE FDD | B1 / B3 / B5 / B8 / B28 | 主流 LTE 频段 |
| LTE TDD | B34 / B38 / B39 / B40 / B41 | TDD LTE 频段 |
| NR FDD | n1 / n3 / n5 / n8 / n28 | 5G FDD 频段 |
| NR TDD | n34 / n38 / n39 / n40 / n41 / n77 / n78 / n79 | 5G TDD 频段 |

#### 1.3.2 传输速率

| 业务 | 下行 | 上行 |
| --- | --- | --- |
| FDD-NR | 226 Mbps | 120 Mbps |
| TDD-NR | 140 Mbps | 35 Mbps |
| LTE CAT4 FDD | 150 Mbps | 50 Mbps |
| LTE CAT4 TDD | 130 Mbps | 35 Mbps |

表中数值为 U560L 芯片组的理论峰值，实际业务速率受网络环境、信号强度、频段配置、链路调度和协议负载等因素影响。

#### 1.3.3 对外接口与存储

| 类型 | 支持能力 |
| --- | --- |
| USB | 1 × USB 2.0 |
| 以太网 | 1 × RGMII |
| UART | 4 × UART |
| 时钟/同步 | 1 × 1PPS |
| 模拟/采样 | 2 × ADC |
| 显示/扩展 | 1 × QSPI |
| Wi-Fi/SDIO | 2 × SDIO |
| SIM | 2 × USIM |
| 音频 | 1 × PCM / I2S |
| 总线 | 1 × I2C |
| 天线 | 1T2R |

| 存储资源 | 容量或扩展方式 | MOD 用途 |
| --- | --- | --- |
| SiP HyperRAM | 256 Mbit（32 MiB） | 正常镜像为 AP 分配 9 MiB，其中 7 MiB 为缓存区、2 MiB 为非缓存区。 |
| SiP NOR Flash | 128 Mbit（16 MiB） | 保存底包、AP 镜像、升级包和 data 卷。 |
| 外部存储 | 外接 SPI Flash、eMMC 或 TF 卡 | 按产品硬件设计选配，并配套相应驱动。 |

存储器标称容量按位计，8 bit = 1 Byte。对外 QSPI 引脚可用于连接 LCD，也可按板级设计用于外部存储扩展。

#### 1.3.4 电气与环境

| 项目 | 参考规格 |
| --- | --- |
| 工作电压 | 3.4 V～4.2 V |
| 典型电压 | 3.8 V |
| 工作温度 | −30 ℃～75 ℃ |
| 扩展温度 | −40 ℃～85 ℃ |

### 1.4 硬件与主机的接口

参考板的 **Type-C** 接口连接模组 USB 控制器。正常启动且 AP 获得 USB 所有权后，默认枚举为一个复合设备，四项功能共占用五个接口号。**Micro-USB** 经调试串口板连接 UART，可在复合设备枚举之前观察 AP 启动日志。

| 主机接口 | 标识 | 用途与接入条件 |
| --- | --- | --- |
| USB RNDIS | MI_00、MI_01 | 控制与数据接口共同组成一张主机网卡。主机从模组获取 LAN 地址，蜂窝拨号完成后可经此上网。 |
| USB AP_DIAG | MI_02 | 主机诊断工具读取 AP 日志，可使用 CLI over AP Diag。 |
| USB AT | MI_03 | 主机收发 AT 命令和响应。产品需要接管该端点时，可关闭默认 AT 处理器并使用第 5.1 节的 USB 会话接口。 |
| USB CP_LOG | MI_04 | 供主机日志工具收集 Modem 的 PS、PHY 日志。 |
| UART3 | Micro-USB 调试串口，Interface 3 | 默认 2,000,000 bit/s、8N1、无流控。可查看日志、输入 CLI。产品独占 UART3 时关闭该口日志和 CLI 接收。 |
| 有线以太网（可选） | RGMII 经板载 PHY 接网口 | 主机可通过网线接入 LAN。板级 PHY 和以太网驱动均须启用。 |

## 2. 系统启动流程

### 2.1 正常启动

![从 BootROM 到 AP 产品入口的正常启动顺序](./pics/u560-mod-boot.svg)

| 阶段 | 执行方 | 动作及进入下一阶段的条件 |
| --- | --- | --- |
| 引导 | BootROM → Boot | BootROM 加载并执行 Boot。Boot 加载 CM3 镜像并转交控制。 |
| 装载运行镜像 | CM3 | 正常路径加载 PS、PHY 和 AP Kernel 镜像，再转入 Cortex-A7 启动入口。 |
| 板级初始化与多核启动 | AP | 进入 `main()` 后，AP 标记上线，初始化 UART、板级引脚、中断控制器和按键，检查开机原因。正常启动时依次释放两个 Cortex-R8 核，PS 与 PHY 开始运行。 |
| Flash 交接与 USB 初始化 | AP、PS | AP 按配置启动 CLI。共享控制头有效时，AP 等待 PS 发布 `C_PS_STRUP_FLASH_USE_DONE`，再挂载 NOR 上的 LittleFS data 卷并处理待落盘的崩溃记录。随后 AP 检查 USB 所有权，归属 AP 时初始化复合设备。 |
| 启动服务 | AP / FreeRTOS | AP 创建 `boot_cont` 任务后启动调度器。该任务恢复日志配置，初始化虚拟串口与 SYS 通道，按配置启动 CP 监控、AT Broker 和主机 AT 处理器。 |
| 交付产品入口 | AP / 产品任务 | 建立 LAN 网桥，按配置启动以太网、蜂窝网卡、AMP 和 RNDIS，随后调用 `t4mod_product_user_entry()`。参考产品在该入口创建 CP 状态任务，负责注册监控和自动拨号。蜂窝联网完成的条件是网卡已取得协商地址。 |

前级引导由型号配套底包提供。AP 公共启动顺序见 `main.c`，板级初始化见 `board_init.c`，产品业务入口见 `user_entry.c`。其中 `nand_lfs_mount()` 是沿用的函数名，MOD 实际挂载 NOR 上的 data 卷，原 AP RootFS 槽位为保留区。

### 2.2 启动分支

| 条件 | 行为 |
| --- | --- |
| 关机充电开机 | AP 在释放 PS、PHY 前进入按键等待。长按 POWER 后，AP 通过 SYS 通道请求 CM3 按正常模式重启。 |
| 电池低电量保护 | 启用控制面和板级电池管理时，正常启动路径在释放 PS、PHY 前检查低电量条件。`evbv1p3_mod` 默认关闭板级电池管理。 |
| 工厂模式或工厂状态不可读 | 平台仍可进入产品入口。参考 `user_entry.c` 仅在工厂标志为 0 时创建自动拨号任务。 |
| OTA 安装重启 | AP 验证签名差分包并设置启动标志。下次引导由 CM3 加载 Recovery，Cortex-A7 执行分区更新，完成后重启进入正常系统。 |

## 3. MOD 软件架构

### 3.1 软件架构图

![MOD 应用层、接口层、中间层、平台与设备层](./pics/u560-mod-software-layers.svg)

### 3.2 层次与职责

| 层次 | 组成 | 职责 |
| --- | --- | --- |
| 应用层（Application Layer） | 产品入口及厂商任务、CLI（`bw_cli`）、主机 AT（`bw_uart_at`）、OTA（`bw_ota`） | 产品决定何时拨号、执行哪些本地命令、何时升级。CLI 接收 UART3 或 AP_DIAG 的命令。OTA 组织查包、暂存、验签和安装。 |
| 接口层（Interface Layer） | 模组公共头文件 `u560_mod.h`，以及网络、存储、HTTP 和诊断组件对上开放的 API | 为应用约定参数、返回值、会话和调用上下文。一个业务可以同时使用模组封装和中间件接口，完整分类见第 5 章。 |
| 中间层（Middle Layer） | AT Broker、网络服务、USB 类服务、HTTP/TLS、CP 监控、诊断与系统监测。lwIP、NAT、netif、LittleFS 及其 NOR 适配 | 串行访问 Modem，管理接口和地址，执行协议处理、转发和文件读写。HTTP 客户端可供 OTA 或厂商应用复用。 |
| 平台与设备层（Platform and Device Layer） | OS（FreeRTOS）、BSP、Driver，以及内存、电源和运行时适配 | 提供调度、队列、时基、内存映射和中断。驱动负责 IPC、VirtIO、USB 控制器、NOR、GPIO，以及可选 SDIO、以太网和 SPI LCD。 |

`Platform/Components` 中的组件按职责归层。例如，`bw_cli` 和 `bw_ota` 实现应用，`bw_network_services` 和 `bw_lfs` 提供中间层服务。USB 控制器驱动收发端点数据，中间层将其组织为 RNDIS 或诊断服务，应用层再决定如何处理主机请求。

### 3.3 蜂窝拨号与主机上网

1. **协商蜂窝连接。** 控制面与蜂窝数据面均启用时，CP 状态任务启用射频。SIM 就绪并首次注册或重新注册到 LTE 或 5G 网络后，任务查询 CID 1。若已激活，直接读取地址。若未激活，配置 `IPV4V6` 上下文并拨号。板级 APN 默认为空，使用签约 APN。
2. **同步 WAN 地址。** CP 状态任务接收 PDP 通知，并定期查询 CID 1。激活后通过 `AT+CGPADDR=1` 获取地址，优先等待双栈，重试后可接受单栈。分配地址与网口当前地址不一致时更新网口。去激活时只清除先前由 PDP 配置到 `5gnet` 的地址族。
3. **转发主机流量。** USB RNDIS 接入 `br-lan`。参考 LAN 地址为 `192.168.100.1/24`，DHCPv4 地址池为 `192.168.100.100–192.168.100.200`。主机的 IPv4 流量经 NAT 从蜂窝网卡 `5gnet` 发出。IPv6 使用 WAN 提供的地址及前缀，LAN 侧按配置通过 RA 和 DHCPv6 服务发布网络参数。
4. **检查连接。** 主机能获得 LAN 地址说明 USB 和本地地址分配已工作。用 CLI 的 `ifconfig` 核对蜂窝网卡地址，再用 `ping` 验证端到端连通性。

### 3.4 持久化与升级

- **业务数据**位于 NOR 偏移 `0x00F80000` 起的 512 KiB data 卷。CLI 从 `/data` 访问，LittleFS 和模组 C 接口直接使用卷内路径。常规挂载发现损坏时，仅对全卷已擦除的介质执行首次格式化。
- **升级暂存**从 `0x00B00000` 开始，主备启动标志各占 4 KiB，签名差分包从 `0x00B02000` 开始。原 MiFi 的 AP RootFS 槽位在 MOD 中保留，当前固件只挂载 data。
- **安装与验收**由 AP 验包并写启动标志，CM3 按标志加载 Recovery，Recovery 校验并逐分区更新。重启后读取升级结果，核对实际 AP/CP 版本及业务启动情况。制包要求、临时区容量和断电恢复边界见《BW U560 FreeRTOS MOD OTA 技术方案》 。

## 4. AP 与 Modem以及CM3通信

![AP 与 Modem 的 AT、VirtIO、AMP 通道及 AP 与 CM3 的 SYS 通道](./pics/u560-mod-ipc.svg)

### 4.1 AP 与 Modem 的控制面和数据面

| 通道 | 传输内容 | 一次交换如何完成 |
| --- | --- | --- |
| AT 虚拟串口 | 产品拨号、主机透传命令、CP 响应及主动上报（URC） | AT Broker 将请求串行写入共享缓冲区，通过核间中断通知 PS。收到响应后，调用方同时检查传输返回码与响应末行。URC 由已注册回调处理。 |
| VirtIO 网络 | `5gnet` 的上下行 IP 业务 | 发送方将报文放入共享缓冲区，通过 virtqueue 描述符提交并通知对端。接收方处理后归还缓冲区。AP 侧将收到的数据交给网络栈或快速转发路径。 |
| AMP 控制 | AP_DIAG 到 CP 的诊断消息、CP 扩展缓冲区授权 | AMP 单独传递控制消息。诊断桥转发请求和响应，缓冲区授权用于确定 AP 数据面可使用的共享内存区域。 |

PDP 地址经 AT 通道取得，配置到 `5gnet` 后，主机报文经 VirtIO 通道收发。AT 可以应答时，仍可分别通过蜂窝网卡就绪状态、已分配地址和收发计数定位数据面问题。

### 4.2 AP 与 CM3 的系统管理通道

AP 与 CM3 通过 SYS 虚拟串口传递电源、休眠、唤醒和复位消息。发送方将消息写入共享内存，通过 AP↔CM3 核间中断通知对端。AP 的 SYS 接收任务解析来帧并按消息类型分发给订阅方。例如，关机充电时长按 POWER，AP 通过该通道请求 CM3 重启。订阅接口及消息类型见 `ap2syscore_comm.h`。接收回调在 SYS 接收任务中运行，使用消息中的数据须在回调返回前复制，回调中应避免阻塞。

### 4.3 启动时的共享状态

| 共享状态 | 使用时机 | 对系统的影响 |
| --- | --- | --- |
| `ap_start` | AP 进入正常初始化时，在有效控制头中标记上线 | CM3 可据此开始处理 AP 的 SYS 通信。 |
| `ps_startup_status` | AP 挂载 data 之前 | 共享头有效时，AP 等待 PS 完成启动阶段的 Flash 访问，避免两核同时操作 NOR。 |
| `ap_useusb` 等所有权信息 | AP 初始化 USB 之前 | 按共享状态判定归属。参考配置在无法确认 AP 所有权时跳过 AP USB 初始化，UART3 仍可用于观察启动日志。 |

## 5. Interface接口

`u560_mod.h` 提供串口、AT、日志、文件、外设和 OTA 的公共接口（第 5.1 节）。网卡、套接字、目录操作和 HTTP 请求使用对应的组件接口（第 5.2～5.4 节）。AP 与 Modem 之间的结构化消息接口称为 CMI（Control Modem Interface），见第 5.5 节。底层收发功能仍在开发中。

参考目标 `u560_vendor_app` 默认取得模组公共头文件、网络服务和 `bw_cmi` 组件的头文件目录，启用 HTTP 时也取得 HTTP 客户端头文件目录。直接使用 lwIP、NAT、LittleFS 或其他组件时，产品目标须引入相应头文件目录、传递依赖和匹配的编译定义。AP 最终目标的私有包含路径不会自动传递给产品目标。目标依赖见产品工程的 `CMakeLists.txt` 和 `components.cmake`。

### 5.1 模组公共接口

以下各项覆盖 `u560_mod.h` 的全部函数声明。

| 功能 | API | 调用约定 |
| --- | --- | --- |
| UART3 | `u560_uart_read()`、`u560_uart_write()`、`u560_uart_on_rx()` | 在任务中按字节读写。接收通知在 ISR 中执行，可用于唤醒接收任务。独占 UART3 时将 `U560_BOARD_UART3_LOG_ENABLE` 设为 0。 |
| 启动模式 | `u560_get_factory_mode()` | 0 为正常模式，正数为工厂标志，−1 表示共享状态不可用。 |
| USB AT 端点 | `u560_usb_session()`、`u560_usb_read()`、`u560_usb_write()` | 前者返回非零表示已配置，并可写出会话号。读写须传入当前会话号，重连后重新获取。写入每次 1～512 字节，返回 0 表示忙，负值表示失败。自定义收发时关闭默认主机 AT 处理器。 |
| 网络 CLI | `u560_netmgr_register_cli()` | 注册 `ifconfig`、`ping` 等网络命令。标准 CLI 启动流程已注册。 |
| CP AT | `u560_at_command()`、`u560_at_on_urc()` | 在任务中提交同步命令，超时单位为毫秒，响应写入调用方缓冲区。检查函数返回码和响应末行，URC 回调应尽快复制所需数据并返回。 |
| data 文件 | `u560_data_read()`、`u560_data_write()` | 路径相对于 data 卷根，例如 `/settings.bin`。写入时创建或截断，返回实际字节数或负错误码。应用检查实际长度。 |
| 日志等级 | `u560_log_set()`、`u560_log_get()`、`u560_log_reset()` | 设置、查询或复位全局及各组阈值。全局默认 INFO，可按 UART、USB、AT、MODEM、OTA、DRIVER 单独覆盖。SIM 卡缺失和网络去注册使用 ERROR，SIM 就绪、注册成功和 PDP 状态变化使用 INFO。 |
| 日志输出 | `u560_log_printf()`、`u560_log_read()`、`u560_log_dropped()` | 按组和等级输出，每次读取并消费一条缓存记录，队列满时累计丢弃数。 |
| 日志持久化 | `u560_log_save()`、`u560_log_restore()` | 将全局及分组等级保存到 data 卷的 `/mod_log.cfg`，或从该文件恢复。 |
| GPIO | `u560_gpio_config()`、`u560_gpio_read()`、`u560_gpio_write()` | 指定引脚，方向参数 0 为输入、1 为输出，电平值为 0 或 1。 |
| SDIO | `u560_sdio_init()`、`u560_sdio_byte()` | 初始化指定 Host，按功能号和地址执行 CMD52 单字节读写。 |
| Ethernet | `u560_eth_set_address()` | 传入文本格式的 IPv4 地址和掩码，配置以太网 LAN 地址。 |
| LCD | `u560_lcd_init()`、`u560_lcd_flush()` | 初始化 SPI 面板并刷新矩形，首尾坐标均包含，16 位像素数量须等于矩形面积。 |
| 本地 OTA | `u560_ota_begin()`、`u560_ota_write()`、`u560_ota_verify()`、`u560_ota_install()` | 开启 AP OTA 后，同一任务按此顺序准备暂存区、从偏移 0 连续写包、验包并安排安装重启。 |
| 升级结果 | `u560_ota_before_reboot()`、`u560_ota_result()` | 注册重启前回调，重启后读取状态和原因。状态 0 未知、1 成功待确认、2 已确认成功、3 失败。参考 Recovery 成功时记录 1。 |
| 在线 OTA | `u560_ota_check()`、`u560_ota_download()` | AP OTA 与 HTTP 同时开启时可见。还需启用 OTA HTTP 才能启动后台任务，否则返回 −1。检查完成且有可用缓存后才发起下载，返回 0 表示任务已启动。 |

SDIO、Ethernet、LCD 默认关闭，相应封装在驱动未编入时返回 −2。板级代码负责供电和引脚复用，产品任务负责串行访问同一外设。

### 5.2 蜂窝控制与网络服务

AT Broker 声明于 `u560_at_broker.h`。控制面启动后，单条产品命令可直接使用 5.1 的封装，需要连续占用通道或处理 PDU 时使用下列组件接口。

| 功能 | API | 说明 |
| --- | --- | --- |
| 生命周期与 CP 状态 | `u560_at_broker_init()`、`u560_is_at_broker_init()`、`u560_at_broker_get_modem_available()`、`u560_at_broker_set_modem_available()` | 启动由平台负责。可用性区分未知、就绪和 CP 异常。 |
| 请求与通知 | `u560_at_broker_send_wait()`、`u560_at_broker_flush_rx()`、`u560_at_broker_set_urc_handler()` | 指定串口通道、总超时、空闲等待时间和接收缓冲区。URC 与模组封装共用注册位置。 |
| 连续事务 | `u560_at_broker_session_begin()`、`u560_at_broker_session_end()` | 在连续命令间保持会话，获取成功后须成对释放。 |
| PDU 与地址解析 | `u560_at_broker_cmgs()`、`u560_at_broker_cmgw()`、`u560_broker_at_extract_cgpaddr()` | 分别执行 PDU 发送、写入 SIM，或从地址查询响应中提取首个带引号的地址。 |

网络服务由 `bw_network_services` 提供，声明文件见下表。平台负责启动共享服务，产品任务可直接使用地址配置、网卡查询和诊断接口。

| 头文件 | API | 用途和条件 |
| --- | --- | --- |
| `u560_lwip_init.h` | `u560_lwip_ensure_ready()` | 确保 lwIP 就绪。 |
| `u560_5gnet.h` | `u560_5gnet_start()`、`u560_5gnet_is_ready()`、`u560_5gnet_get_netif()`、`u560_5gnet_get_device()`、`u560_5gnet_get_diag()` | 启动或查询蜂窝数据通道，取得 lwIP 网卡、VirtIO 设备和诊断快照。网卡就绪与 PDP 已分配地址是两个状态。 |
| `u560_5gnet.h` | `u560_5gnet_apply_addresses()`、`u560_5gnet_set_dhcpv6_lan_mode()`、`u560_5gnet_enable_dhcp6_stateful()` | 应用协商地址并返回地址族位掩码（IPv4=1，IPv6=2）。LAN 模式在 WAN 连接前设置，WAN 有状态 DHCPv6 在网卡建立且已配置 IPv6 地址后启用。 |
| `u560_netmgr.h` | `u560_netmgr_register_netif()`、`u560_netmgr_register_netif_ex()`、`u560_netmgr_set_default_netif()` | 注册网卡、别名和默认接口，扩展形式可指定 WAN/LAN 角色。 |
| `u560_netmgr.h` | `u560_netmgr_get_default_netif()`、`u560_netmgr_get_wan_netif()`、`u560_netmgr_get_lan_netif()`、`u560_netmgr_find_netif()`、`u560_netmgr_next_netif()` | 查询默认接口、按角色或名称查找网卡，或从初值 0 的游标开始遍历。 |
| `u560_netmgr.h` | `u560_netmgr_get_netif_kind()`、`u560_netmgr_get_netif_role()`、`u560_netmgr_get_netif_alias()`、`u560_netmgr_register_cli()` | 读取类型、角色、别名，网络 CLI 注册见 5.1。 |
| `dhcp_server.h` | `dhcp_server_start()`、`dhcp_server_stop()`、`dhcp_server_is_running()`、`dhcp_server_reload_config()` | 启停 DHCPv4 服务，查询运行状态、重载配置。 |
| `dhcp_server.h` | `dhcp_server_get_clients()`、`dhcp_server_get_client_count()`、`dhcp_server_get_wlan_client_count()`、`dhcp_server_get_wlan_client_count_with_fdb_fallback()` | 在 TCP/IP 线程中枚举租约、统计客户端。后两项供含无线桥端口的配置使用。 |
| `dhcp_server.h` | `dhcp_server_set_wan_mode()`、`dhcp_server_set_offer_gateway()`、`dhcp_server_get_offer_dns()`、`dhcp_server_forcerenew_all()` | 根据 WAN 状态设置网关与 DNS 选项，查询发布的 DNS，通知客户端更新租约。 |
| `u560_ra_server.h` | `u560_ra_server_attach()`、`u560_ra_server_start()`、`u560_ra_server_set_stateful()`、`u560_ra_server_send_now()`、`u560_ra_server_deprecate_prefix()`、`u560_ra_server_stop()` | 在 LAN 发布 IPv6 路由通告。前缀变更或撤销时先发布旧前缀失效通告，再停止服务。 |
| `u560_dhcp6_server.h` | `u560_dhcp6_server_start()`、`u560_dhcp6_server_set_stateful()`、`u560_dhcp6_server_stop()` | 按 LAN 接口、/64 前缀和地址后缀范围启动 DHCPv6，切换模式或停止。 |

### 5.3 lwIP、netif 与 NAT

下表列出网络业务和平台集成常用入口。Socket/Netconn 供任务使用，直接操作协议栈对象、网桥转发表或 NAT 表时，遵守对应头文件的 TCP/IP 线程及核心锁约定。

| 接口声明 | 主要 API | 用途 |
| --- | --- | --- |
| `lwip/sockets.h` | `lwip_socket()`、`lwip_bind()`、`lwip_listen()`、`lwip_accept()`、`lwip_connect()`、`lwip_send()`、`lwip_recv()`、`lwip_sendto()`、`lwip_recvfrom()`、`lwip_setsockopt()`、`lwip_close()` | TCP/UDP 套接字，提供客户端、监听服务和数据报收发。 |
| `lwip/api.h`、`lwip/netdb.h` | `netconn_new()`、`netconn_connect()`、`netconn_write()`、`netconn_recv()`、`netconn_close()`、`netconn_delete()`、`lwip_getaddrinfo()`、`lwip_freeaddrinfo()` | 顺序式连接 API 和主机名解析。 |
| `lwip/netif.h`、`lwip/tcpip.h` | `netif_find()`、`netif_is_up()`、`netif_is_link_up()`、`tcpip_callback()` | 查找 lwIP 网卡、区分管理状态与链路状态，向 TCP/IP 线程投递工作。 |
| `u560_netif.h` | `u560_netif_init()`、`u560_netif_start()`、`u560_netif_reconfig_lan_addr()`、`u560_netif_has_active_client_port()`、`u560_netif_get_conn_type()`、`u560_netif_get_learned_client_info()`、`u560_netif_get_wlan_fdb_client_count()` | 建立 LAN 网桥、重配地址，查询有效端口与已学习的客户端。 |
| `u560_eth_netif.h` | `eth_netif_add()`、`eth_netif_start()`、`eth_netif_set_lan_addr()`、`eth_netif_force_rebind()` | 可选以太网的网卡接入、LAN 地址设置及重新绑定。 |
| `lwip_ping.h` | `lwip_ping_options_init()`、`lwip_ping_run()`、`lwip_ping_run_ipv4_string()` | 设置次数、超时和绑定网卡，执行探测并取得收发统计。 |
| `nat.h`、`lwip_nat.h` | `nat_enable()`、`nat_disable()`、`ipv4_nat_entry_foreach()`、`ip4_nat_recv()`、`ip4_nat_forward()` | 按网卡启停 NAT、枚举映射。后两项为协议栈接收和转发路径的钩子。 |
| `nat_firewall.h`、`net_config.h` | `nat_firewall_config_defaults()`、`nat_firewall_config_validate()`、`nat_firewall_config_get()`、`nat_firewall_config_apply()`、`net_config_firewall_validate()`、`net_config_firewall_save_async()`、`net_config_firewall_load()`、`net_config_nat_save()`、`net_config_nat_load()` | 校验并应用规则，异步保存防火墙配置，保存或加载静态 NAT 映射。`net_config_firewall_validate_nolock()` 要求调用方已持有核心锁。 |
| `u560_fast_nat.h` | `u560_fast_nat_set_enabled()`、`u560_fast_nat_is_enabled()`、`u560_fast_nat_get_stats()`、`u560_fast_nat_reset_stats()` | 动态控制 IPv4 快速转发，查看命中、回退及丢包计数。 |
| `u560_client_traffic.h` | `u560_client_traffic_configure()`、`u560_client_traffic_watch()` | 按客户端 MAC 配置上下行限速，开启短时流量采集。 |

### 5.4 LittleFS、HTTP 与平台服务

| 接口声明 | 主要 API | 用途和边界 |
| --- | --- | --- |
| `nand_lfs_port.h` | `nand_lfs_mount()`、`nand_lfs_partition_total_bytes()`、`nand_lfs_partition_block_size()` | 适配介质为 NOR。启动流程挂载 data，使用 `g_lfs_data_mounted` 判断是否就绪，`g_lfs_data` 是该卷实例。 |
| `lfs.h` | `lfs_file_open()`、`lfs_file_read()`、`lfs_file_write()`、`lfs_file_seek()`、`lfs_file_size()`、`lfs_file_truncate()`、`lfs_file_sync()`、`lfs_file_close()` | 对已挂载卷使用文件句柄，可按偏移读写、同步和截短文件。 |
| `lfs.h` | `lfs_mkdir()`、`lfs_dir_open()`、`lfs_dir_read()`、`lfs_dir_close()`、`lfs_stat()`、`lfs_rename()`、`lfs_remove()`、`lfs_fs_size()` | 管理目录和文件，卷使用量以块计，换算字节时乘以分区块大小。 |
| `bw_http_client.h` | `bw_http_get()`、`bw_http_post()`、`bw_http_post_interruptible()`、`bw_http_errstr()` | 启用 HTTP 后提供 GET/POST、分块响应回调和错误说明。可取消的 POST 仅支持明文 HTTP，取消回调须非阻塞。 |
| `bw_http_client.h` | `bw_http_default_ca_der()`、`bw_http_default_ca_der_len()`、`bw_http_private_ca_der()`、`bw_http_private_ca_der_len()`、`bw_http_public_ca_der()`、`bw_http_public_ca_der_len()`、`bw_http_set_log_level()`、`bw_http_get_log_level()` | 获取编译时 CA 数据及长度，设置或读取客户端日志等级，HTTPS 选项由 `bw_http_options_t` 指定。 |
| `usb_cdc_handle.h`、`usb_rndis_netif.h` | `u560_usb_transport_ready()`、`u560_usb_profile_uses_rndis()`、`u560_usb_rndis_netif_is_ready()`、`u560_usb_rndis_netif_is_host_connected()`、`usb_rndis_get_io_stats()`、`usb_rndis_get_drop_stats()` | 查询 USB 传输、RNDIS 网卡和主机连接状态，读取数据面统计。初始化和端点回调由 USB 组件负责。 |
| `u560_cp_monitor.h`、`sys_monitor.h` | `u560_cp_monitor_get_diag()`、`sys_monitor_get_status()`、`sys_monitor_enable()`、`sys_monitor_disable()`、`sys_monitor_is_enabled()`、`sys_monitor_set_recovery_policy()`、`sys_monitor_get_recovery_policy()` | 查询 CP 事件及多核心跳，设置监测状态和恢复策略。监测器初始化与启用分别控制。 |
| `ap_sleep_ctrl.h`、`u560_netbuf_budget.h` | `ap_sleep_is_ready()`、`ap_sleep_ctrl_get_flags()`、`ap_sleep_ctrl_set_flags()`、`u560_netbuf_budget_get()`、`u560_netbuf_budget_table()` | 平台集成侧可查询或选择休眠策略，并按类别查询网络缓冲区预算。 |

### 5.5 CMI 消息接口（底层开发中）

CMI 使用消息 ID 和参数结构描述 AP 向 Modem 提交的请求。`bw_cmi` 提供发送入口，各业务头文件定义消息内容。见 [bwCmiExt.h](../Platform/Components/bw_cmi/inc/bwCmiExt.h) 和[消息定义目录](../Platform/interface/include/)。

| 接口头文件 | 已定义的消息和参数 |
| --- | --- |
| `AtcTafComm.h` | `D_AT_EVENT_*` 消息 ID、基础类型和通用确认结构。确认消息以 `_CNF` 结尾，主动上报以 `_IND` 结尾。 |
| `AtcTafGenIf.h` | 通用控制，包括 `CMEE` 错误报告模式和 `CFUN` 功能等级的请求与确认。 |
| `AtcTafDevIf.h` | 设备信息，包括厂商、型号、软件版本和 IMEI 的查询参数及响应字段。 |
| `AtcTafSimIf.h` | SIM 身份、PIN 状态及解锁参数。`CPIN` 查询响应区分未插卡、就绪和需要 PIN 等状态。 |
| `AtcTafNwIf.h` | 网络注册、运营商选择和信号质量。`C5GREG` 查询确认可携带最多 8 项网络允许的 S-NSSAI，`CMICO` 查询确认区分请求的 MICO 模式和当前模式。 |
| `AtcTafDataIf.h` | PDP 上下文、激活、地址和 5G QoS。`CGDCONT` 查询确认最多列出 15 个上下文，`C5GQOS` 查询确认为每项记录 CID、5QI 及上下行保证和最大流比特率。 |
| `AtcTafSmsIf.h` | 短信存储、格式、读取和 PDU 发送等请求参数。多项确认参数在头文件中标为 `TBD`。 |

**发送请求。** `bwCmiReq(UINT32 usr_id, UINT32 msg_id, UCHAR *msg_ptr, UINT32 msg_len)` 接收调用方标识、消息 ID、参数指针和字节数。先包含 `AtcTafComm.h` 和相应业务头文件，再包含 `bwCmiExt.h`。例如，`D_AT_EVENT_CFUN` 请求使用 `ST_ATC_CFUN_PARAMETER`，长度为 `sizeof(ST_ATC_CFUN_PARAMETER)`。

**返回值。** `bwCmiReq()` 将参数复制到发送帧，返回本地入队结果 `BW_CMI_SEND_RST_ENUM`。`BW_CMI_SEND_SUCCESS`（0）表示入队成功，`BW_CMI_SEND_FAILED`（1）表示入队失败。CP 的业务结果由对应确认消息表达，通用确认结构 `ST_ATC_RSP_PARAMETER` 包含结果 `ucValue`（`CMI_RESULT_OK` 或 `CMI_RESULT_ERR`）和原因码 `usCause`。

**实现进度。** 当前发送任务临时使用 AT 虚拟串口。接收任务仅读取字节，确认和主动上报的解析、分发仍在开发中。参考产品的 `demo_sendCmee()` 和 `demo_sendCfun()` 分别演示 `CMEE` 和 `CFUN` 请求，对应的确认回调仅为占位。默认拨号任务仍通过 `u560_at_command()` 完成注册查询和 PDP 激活。见 [CMI 收发实现](../Platform/Components/bw_cmi/src/bwCmi.c)和[参考产品拨号代码](../Projects/t4mod/evbv1p3_mod/user_entry.c)。

## 6. SDK 结构与使用说明

### 6.1 SDK 目录结构

以下目录均相对于 SDK 根目录 ，`build.bat` 位于该目录。

| 目录 | 内容与用途 |
| --- | --- |
| `Projects/t4mod/evbv1p3_mod/` | 参考产品工程。包含板级配置、产品入口、功能配置和 OTA 验签公钥。 |
| `Projects/t4mod/common/`、`Projects/t4mod/cmake/` | AP 启动代码、BSP、FreeRTOS 配置、链接布局及组件构建规则。 |
| `Platform/interface/` | 模组公共 API 的声明和封装，产品应用通过 `u560_mod.h` 调用。 |
| `Platform/Components/`、`Platform/Network/`、`Platform/ThirdParty/` | 包含 CLI、OTA、网络服务等组件，以及 lwIP、NAT、网卡适配、LittleFS 和 mbedTLS。 |
| `Platform/Os/`、`Platform/Driver/` | FreeRTOS 内核与移植、芯片和外设驱动。 |
| `cpbin/`、`recovery/` | 按模组型号配套的 Boot、CP、PHY 和 NV 底包，以及构建升级程序的 Recovery 工程。 |
| `CMake/`、`tools/` | 工具链配置、ARM GCC/Make、内存布局检查、镜像打包和差分升级工具。 |
| `build/`、`docs/` | `build/` 保存各配置的构建产物，`docs/` 保存开发板手册、OTA 方案和本规格书。 |

### 6.2 编译环境与构建入口

使用 Windows CMD 进入 SDK 根目录。将 Python 3.10 或更高版本、CMake 3.18 或更高版本加入 `PATH`。ARM GCC 和 GNU Make 随 SDK 提供，构建脚本自动配置工具链。SDK 路径含空格或非 ASCII 字符时，将 `TEMP` 设为不含空格的 ASCII 路径，以便脚本创建临时目录联接。

构建时用 `-p` 选择产品工程、`-m` 选择模组底包。按目标型号执行对应命令。

| 模组型号 | CMD 构建命令 | 默认镜像目录 |
| --- | --- | --- |
| t4modv4（默认） | `build.bat` | `build/evbv1p3_mod-t4modv4/image/` |
| t4modv2 | `build.bat -p evbv1p3_mod -m t4modv2` | `build/evbv1p3_mod/image/` |

### 6.3 功能配置

在构建命令后追加 `-D选项=ON` 或 `-D选项=OFF` 可覆盖默认值。例如，装有 Ethernet PHY 的 t4modv4 开发板可使用 `build.bat -p evbv1p3_mod -m t4modv4 -DU560_ENABLE_ETHERNET=ON` 启用以太网驱动。

| 主要 CMake 开关 | 默认 | 影响 |
| --- | --- | --- |
| `U560_ENABLE_USB`、`U560_ENABLE_CLI` | ON | USB 复合设备和 CLI 可分别裁剪。关闭 CLI 后，日志仍按日志配置输出。 |
| `U560_ENABLE_CONTROL_PLANE`、`U560_NETWORK_5GNET` | ON | 分别控制 Modem AT/CP 监控与蜂窝数据面。参考自动拨号依赖两者。 |
| `U560_ENABLE_UART_AT` | ON | 依赖 USB 和控制面。USB AT 与 AP_DIAG 共用处理器，本地处理 `AT+REBOOT`、`AT+RESET`、`AT^CPLOGLEVEL`，其余有效命令交给 CP。 |
| `U560_ENABLE_AMP`、`U560_ENABLE_SLEEP`、`U560_ENABLE_AP_CRASH_STORE` | ON | 分别控制 AMP 服务、AP 低功耗及 AP 异常记录持久化。 |
| `U560_FAST_NAT_DEFAULT_ENABLE`、`U560_FAST_NAT_FORWARD_ENABLE` | ON | 分别控制启动时启用快速路径及直接转发。 |
| `U560_ENABLE_SDIO`、`U560_ENABLE_ETHERNET`、`U560_ENABLE_LCD` | OFF | 按板级外设分别启用。 |
| `U560_ENABLE_OTA`、`U560_ENABLE_HTTP`、`U560_ENABLE_OTA_HTTP` | OFF | 本地包升级只要求第一项，通用 HTTP 客户端只要求第二项，SDK 在线升级要求三项同时启用并配置服务端。 |

### 6.4 接入产品业务

1. 以 `Projects/t4mod/evbv1p3_mod/` 为基础建立产品目录，使用 `-p <产品目录名>` 指定工程。
2. 在 `board_config.h` 设置 UART、USB 标识、APN 和 OTA 服务参数，在 `board_init.c` 配置板级电源和引脚。
3. 在 `user_entry.c` 的 `t4mod_product_user_entry()` 中启动产品任务。该入口运行在 FreeRTOS 任务上下文，可创建业务任务后返回。模组封装与中间件开放接口见第 5 章。
4. 在 `product.cmake` 的 `T4MOD_PRODUCT_APP_SOURCES` 中登记新增业务源文件，再按目标型号和功能配置构建。

### 6.5 镜像与烧录

构建结束时，以终端输出的 `Module image` 路径为准。附加功能参数会生成独立的配置目录。烧录时，在下载工具中选择该目录下的 `download_apusb.xml`，使用与目标模组匹配的同一套镜像。

| 文件 | 用途 |
| --- | --- |
| `download_apusb.xml` | 下载工具使用的烧录清单。 |
| `ap_kernel.bin` | 正常启动时使用的 AP 固件镜像。 |
| `updater.bin` | Recovery 升级程序，制备差分包时使用设备已安装版本对应的文件。 |

开发板连接、驱动安装和烧录操作见《BW U560 FreeRTOS MOD 开发板使用手册》。差分包制作、验签和掉电恢复见《BW U560 FreeRTOS MOD OTA 技术方案》。
