# BW U560 FreeRTOS MOD 开发板使用手册

![BlueWave 标志](./pics/u560-board-logo.png)

## 目录

- [前言](#preface)
  - [概述](#overview)
  - [读者对象](#audience)
  - [适用平台](#platform)
  - [缩略语/术语/关键字](#terms)
  - [更新记录](#history)
- [1. U560 FreeRTOS MOD 开发板](#board)
  - [1.1 U560 FreeRTOS MOD 开发板](#board-intro)
  - [1.2 开发板外接设备及上电步骤](#power-on)
- [2. 开发板驱动及软件烧录](#flashing)
  - [2.1 PC 驱动及工具](#pc-tools)
  - [2.2 PC 驱动及 VC 运行库安装](#driver-install)
  - [2.3 软件烧录升级](#firmware-download)
- [3. 开发板 Log 抓取](#logs)
  - [3.1 AP Log 抓取](#ap-log)
    - [3.1.1 AP Diag Log 抓取](#ap-diag)
    - [3.1.2 AP Uart Log 抓取](#ap-uart)
    - [3.1.3 CLI支持](#313-cli支持)
  - [3.2 CP Log 抓取](#cp-log)
    - [3.2.1 CP Diag Log 抓取](#cp-diag)
    - [3.2.2 CM3 Uart Log 抓取](#cp-uart)
- [4. 开发板业务流程](#operation)
  - [4.1 常规使用](#normal-use)
  - [4.2 系统重置功能](#reset)

<a id="preface"></a>

## 前言

<a id="overview"></a>

### 概述

本文档用于指导使用必博 U560 FreeRTOS MOD 开发板，内容包括开发板介绍、软件烧录和 Log 抓取等。

<a id="audience"></a>

### 读者对象

本文档适用于熟悉和使用 U560 FreeRTOS MOD 开发板的研发、测试工程师等。

<a id="platform"></a>

### 适用平台

| 芯片平台 | 版本    |
| --- | --- |
| U560T4MODEVB | 1.3/1.4 |

<a id="terms"></a>

### 缩略语/术语/关键字

| 关键字 | 英文全名 | 中文释义 |
| --- | --- | --- |
| MOD | Mobile Module | 无线数据终端模组 |
| AP | Application Processor | 应用处理器 |
| CP | Communication Processor | 通信处理器 |
| USB | Universal Serial Bus | 通用串行总线 |
| UART | Universal Asynchronous Receiver/Transmitter | 通用异步收发器 |
| RGMII | Reduced Gigabit Media Independent Interface | 精简吉比特介质独立接口 |
| RNDIS | Remote Network Driver Interface Specification | 远程网络驱动接口规范 |

<a id="history"></a>

### 更新记录

| 文档版本 | 发布日期 | 作者 | 修改说明 |
| --- | --- | --- | --- |
| V1.0 | 2026-08-24 | yun.gao | 初版 |
| V1.1 | 2026-12-02 | rovin.yu | 根据MOD SDK功能修改 |

<a id="board"></a>

## 1. U560 FreeRTOS MOD 开发板

<a id="board-intro"></a>

### 1.1 U560 FreeRTOS MOD 开发板

**开发板介绍**

![开发板接口、按键和指示灯标注](./pics/u560-board-board-layout.png)

**开发板连接**

![开发板天线、电池、SIM 卡与 USB 连接](./pics/u560-board-board-connections.png)

<a id="power-on"></a>

### 1.2 开发板外接设备及上电步骤

1. 将 SIM 卡插入卡槽，默认使用第一个卡槽（SIM1）。
2. 分别在 `MAIN`、`DIV` 和 `WIFI ANT` 接口接入天线。支持的频率为 703～960 MHz、1710～2700 MHz 和 3300～5000 MHz。
3. 如需让 PC 通过网线上网，使用网线将开发板的 `RGMII` 接口与 PC 相连。
4. 将电池接入 `VBAT INPUT` 电源插座。电池参考规格为标称电压 3.7 V、充电限制电压 4.2 V。如果使用 DC 电源供电（配合拨码开关使用），按键部分也需要作调整，所以建议直接使用电源供电。
5. 使用两根 USB 线，分别将开发板的 Type-C 和 Micro-USB 接口连接至 PC。
6. 长按 `PWRKEY` 开机，`STATUS` 指示灯闪烁。联网成功后，可通过 USB RNDIS 联网。

<a id="flashing"></a>

## 2. 开发板驱动及软件烧录

<a id="pc-tools"></a>

### 2.1 PC 驱动及工具

**Windows PC 驱动及 VC 运行库**

| 名称 | 用途 |
| --- | --- |
| `UsbDriver` | BlueWave USB 驱动 |
| `cp2108` | 串口小板驱动 |
| `vc_redist` | VC 运行库 |

**软件烧录升级工具**

使用 `DownloadTool_R1.0.26.3202` 或以上版本的 DownloadTool。

<a id="driver-install"></a>

### 2.2 PC 驱动及 VC 运行库安装

1. 运行 `InstallDriver.exe` 安装 BlueWave USB 驱动。

   ![BlueWave USB 驱动安装程序](./pics/u560-board-usb-driver.png)

2. 运行 `CP210xVCPInstaller_x64.exe` 安装串口驱动。

   ![CP210x 串口驱动安装程序](./pics/u560-board-uart-driver.png)

3. 运行 `vc_redist.x64.exe` 安装 VC 运行库。

<a id="firmware-download"></a>

### 2.3 软件烧录升级

1. DownloadTool 为免安装软件。解压后，启动 `DownloadTool.exe`。

   ![DownloadTool 程序目录](./pics/u560-board-downloadtool-program.png)

2. 通过以下任一方式让开发板进入 Dloader 烧录模式。

   - 接入电池后，按 `USB_BOOT` + `PWRKEY` 开机。
   - 在开机状态下，发送 `AT+SYSTEMRESET=1` 指令。
   - 在开机状态下，按 `USB_BOOT` + `RESET` 复位。

   在 Windows 设备管理器中看到 **BlueWave Dloader** 端口，表示开发板已进入烧录模式。

   ![Windows 设备管理器中的 BlueWave Dloader 端口](./pics/u560-board-dloader-port.png)

3. 选择要烧录的软件包。下图为软件包内容示例。

   ![烧录软件包文件示例](./pics/u560-board-firmware-files.png)

4. 在 DownloadTool 中点击选择烧录文件的按钮，进入软件目录，选择 `download_apusb.xml` 并点击**打开**。

   ![DownloadTool 选择升级文件](./pics/u560-board-downloadtool-select.png)

   ![选择 download_apusb.xml 下载配置文件](./pics/u560-board-download-xml.png)

5. 打开设置，在**选项**页确认**保留备份NV**的勾选状态。

   - 已烧写和校准过的开发板：必须勾选，防止擦除已有校准参数。
   - 首次烧写的开发板：取消勾选。

   ![打开 DownloadTool 设置](./pics/u560-board-download-settings.png)

   ![设置页中的保留备份 NV 选项](./pics/u560-board-backup-nv.png)

6. 点击**开始任务**进行烧录。出现 `Plug Out` 提示时表示烧写完成。点击**停止**结束烧写，开发板会自动重启。

   ![烧录进度达到 100%，状态为 PASS](./pics/u560-board-flashing-pass.png)

   ![DownloadTool 提示 Plug Out](./pics/u560-board-flashing-complete.png)

**开发板软件烧录升级注意事项**

- 保持 PC 端 USB 端口稳定、供电正常，否则可能导致烧录失败。
- 升级已烧写且校准过的设备时，必须勾选**保留备份NV**，以保留设备校准参数。

<a id="logs"></a>

## 3. 开发板 Log 抓取

<a id="ap-log"></a>

### 3.1 AP Log 抓取

AP Log同时输出到 **AP Diag**和 **AP Uart**。

<a id="ap-diag"></a>

#### 3.1.1 AP Diag Log 抓取

**bwDiag 工具文件列表**

![bwDiag 工具文件列表](./pics/u560-board-bwdiag-files.png)

1. 启动**AP Diag**。
2. 开发板正常开机并通过 USB 连接至 PC 后，在 Windows 设备管理器的**端口**列表中确认 **BlueWave AP Diag** 端口正常显示。

   ![设备管理器中的 BlueWave AP Diag 端口](./pics/u560-board-ap-diag-port.png)

3. 打开 `bwDiag.exe`，切换到“**AP Diag**”界面，点击**Refresh**后，点击 **Open** 开始抓取日志。需要保存时，使用 **Save Log**。

   ![bwDiag 中选择并打开 AP Diag 端口](./pics/u560-board-ap-diag-open.png)

   ![bwDiag 抓取 AP Diag 日志](./pics/u560-board-ap-diag-log.png)

<a id="ap-uart"></a>

#### 3.1.2 AP Uart Log 抓取

1. 将串口板接入开发板，通过 Micro-USB 连接至 PC 的 USB-A 接口。开机后，在设备管理器的**端口**列表中确认 **Interface 3** 正常显示。

   ![设备管理器中的 Interface 3](./pics/u560-board-ap-uart-port.png)

3. 打开 `bwDiag.exe`，切换到”**AP Uart**“界面，在 **Port** 列表中选择 **Interface 3** 对应的端口，将波特率设为 `2000000`，点击 **Open** 开始抓取日志。需要保存时，使用 **Save Log**。

   ![bwDiag 中选择并打开 AP Uart 端口](./pics/u560-board-ap-uart-open.png)

   ![bwDiag 抓取 AP Uart 日志](./pics/u560-board-ap-uart-log.png)

#### 3.1.3 CLI支持

bwDiag v2026.09.20支持AP Uart Shell CLI以及CLI via AP Diag。

1. 在AP Uart里面直接输入CLI命令，示例如下。
   ![u560-board-ap-uart-cli](./pics/u560-board-ap-uart-cli.png)
2. 底部勾选“CLI via AP Diag”，在Send框中输入CLI命令，然后点击Send按钮

![u560-board-ap-diag-cli](./pics/u560-board-ap-diag-cli.png)

<a id="cp-log"></a>

### 3.2 CP Log 抓取

<a id="cp-diag"></a>

#### 3.2.1 CP Diag Log 抓取

使用 BlueWaveDM 工具，要求 `BlueWaveDM_1.3.1` 或以上版本。

![BlueWaveDM 工具文件列表](./pics/u560-board-bluewavedm-files.png)

**CP Log 抓取方法**

1. 通过 Type-C 将开发板连接至 PC 的 USB-A 接口。开机后，在 Windows 设备管理器的**端口**列表中确认 **BlueWave CP Log** 正常显示。

   ![设备管理器中的 BlueWave CP Log 端口](./pics/u560-board-cp-diag-port.png)

2. 运行 `BlueWaveDM.exe`，点击 **Connect** 进行设备连接设置。工具通常会自动检测端口，并将 **ComPort** 设为 **BlueWave CP Log**。如果未出现该端口，点击 **Refresh**，并确认设备管理器中是否显示 **BlueWave CP Log**。点击 **OK** 后开始抓取 Modem 日志。LOG 配置建议使用推荐设置。

   ![BlueWaveDM 连接按钮](./pics/u560-board-cp-diag-connect.png)

   ![BlueWaveDM 中选择 CP Log 串口](./pics/u560-board-cp-diag-settings.png)

3. 保存 Modem log 时，先点击 **Stop**，确保所有日志完整保存。点击 **Log Path** 可快速打开保存目录。默认位置为 BlueWaveDM 程序同目录下的 `LogData` 子目录。每次连接抓取的日志单独保存，目录名为日期时间戳，例如 `20260825_164602`。

   ![BlueWaveDM 的 Stop 和 Log Path 按钮](./pics/u560-board-cp-log-path.png)

   ![按日期时间保存的 Modem 日志目录](./pics/u560-board-cp-log-folders.png)

   当 CP 运行出现 Assert 异常时，BlueWaveDM 会自动抓取 Dump 信息。出现 `[phy]: dump mem 1f:area1 done` 后表示 Dump 抓取完成。点击 **Stop**，确保 Dump 信息完整保存。

   ![BlueWaveDM 抓取 CP Assert 后的 Dump](./pics/u560-board-cp-assert-dump.png)

   ![Dump 日志文件目录](./pics/u560-board-cp-dump-files.png)

**BlueWaveDM Modem Log 工具注意事项**

无论是正常抓取 Modem log，还是抓取 Assert 后的日志，保存前均需先点击 **Stop**，以确保完整保存所有 Log 信息。

<a id="cp-uart"></a>

#### 3.2.2 CM3 Uart Log 抓取

使用 SSCom、LLCom 等串口工具连接 **Interface 2** 端口，将波特率设为 `115200`，即可抓取 CM3 boot Log，可以观察cm3读取pmic信息以及加载AP image，启动AP的log。

![串口工具抓取 CP Uart 日志](./pics/u560-board-cm3-uart-log.png)

<a id="operation"></a>

## 4. 开发板业务流程

<a id="normal-use"></a>

### 4.1 常规使用

1. 上电开机后，AP 控制 CP 自动拨号，启动USB功能
2. **USB 上网**。通过 Type-C 将开发板连接至 PC 的 USB-A 接口，开机初始化成功后会自动启用 USB RNDIS 上网功能。

<a id="reset"></a>

### 4.2 系统重置功能

长按 `USB_BOOT` 键启动系统重置。重置后，Data分区被清除，CP的NVRW分区被重置。

---

BlueWave Technologies Proprietary and Confidential.
