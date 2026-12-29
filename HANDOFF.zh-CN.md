# Stamp Phone 开发与无线更新

硬件为 **M5Stack Stamp-P4X + Stamp-AddOn C6 For P4**。P4 负责投屏接收、解码和网页，C6 提供 Wi-Fi 和蓝牙。控制台支持绝对坐标点按，另有相对鼠标触控板。这里的 EspHub MCP 用于管理板子和更新固件。手机控制 MCP 尚未实现。

## 先判断是否需要注册

用自己的账号登录 [EspHub 设备列表](https://app.esphub.ai/devices)，核对板型 `m5stack/stamp-p4x`、设备名和 C6 的 Wi-Fi MAC。能在同一局域网找到投屏设备，不代表当前账号有权限更新固件。

| 设备情况 | 接下来怎么做 |
| --- | --- |
| 当前账号能管理原设备，设备在线 | 跳过 USB 注册，直接做 App OTA。原有 Wi-Fi 和蓝牙配对会保留。 |
| 原设备已登记在其他账号下 | 先由原持有人执行 OTA。若必须换账号，先和持有人确认是否允许清空重刷。不要共享账号、设备令牌或 NVS 文件。 |
| 全新板，或已明确允许清空重刷 | 按下方 USB 流程注册。新登记需要重新配置网络，蓝牙也要重新配对。 |

同一块板子换了账号，当前 EspHub 的 USB 识别只会匹配登录人名下的记录。若页面显示 **New board**，继续首刷会擦除原应用和非易失存储区（NVS），其中包括设备身份、Wi-Fi 和配对记录。只查看设备列表不会改动板子。

## 首次 USB 注册

1. 用数据线连接 P4X，确认 C6 已装好。电脑用 Chrome 或 Edge 登录 [Stamp-P4X 板型页](https://esphub.ai/boards/m5stack/stamp-p4x)。
2. 点 **Flash**，选择 **EspHub Bootloader**，点 **Connect USB** 并选对串口。仅当准备进行全新注册时，才填写 2.4 GHz Wi-Fi 并确认刷写。密码只在本机设置页输入。
3. 等设备列表显示 **Online** 且处于 **Bootloader** 模式。以后通过网络更新 App，只需保持供电。切换到其他网络时，在设备页的 **Wi-Fi networks** 中管理网络。
4. 需要通过 Agent 操作时，用设备持有人的账号授权 [EspHub MCP](https://api.esphub.ai/mcp)，参考 [EspHub 操作说明](https://esphub.ai/SKILL.md)。

## 修改与编译

使用 ESP-IDF **v5.5.4**，先激活对应开发环境。仓库已包含 EspHub SDK 组件，首次构建需联网下载锁定的托管组件。

```sh
git clone https://github.com/okou-ai/stamp-phone.git
cd stamp-phone
idf.py -D IDF_TARGET=esp32p4 app
python -m esptool --chip esp32p4 image_info --version 2 build/stamp-phone.bin
```

| 想改什么 | 入口 |
| --- | --- |
| 投屏画面、点击位置、进度条 | `main/index.html` |
| iPhone 上的 100 点验证页 | `main/probe.html` |
| 点按请求校验、过期画面检查 | `main/web.c`、`main/video.c` |
| BLE 触摸与鼠标报告 | `main/touch.h`、`main/mouse.c` |
| 局域网授权、临时会话 | `main/lan.c` |
| 开机自检、状态事件 | `main/main.c` |

两个网页都打包在固件里。修改网页也要重新编译并 OTA。更新前在 `CMakeLists.txt` 改版本号，或在构建时传入 `-D PROJECT_VER=你的版本号`，方便核验。编译后检查镜像校验结果，用 `shasum -a 256 build/stamp-phone.bin` 记录摘要。

## App OTA

只上传 **`build/stamp-phone.bin`**。保留原 Launcher、分区表、NVS 和数据分区。忽略编译器最后给的 USB 刷写建议，包括 `idf.py app-flash` 和 `idf.py flash`。这里 `0x20000` 指向第一个 Launcher 分区，不能写入 App。也不要上传整包镜像。编译器可能提示两个 Launcher 分区放不下应用，核对实际目标是独立的 `app` 分区且容量足够。

可以把下面这段交给已经连上 EspHub MCP、能读到本地构建结果的编码 Agent。先指定目标设备名和 C6 MAC，避免选错同型号板子。

> 调用 devices_list 和 devices_get 核对目标设备、在线状态、现有应用版本和启动会话。用 ota_prepare_upload，kind 为 app，size 为 build/stamp-phone.bin 的实际字节数。按照返回的 URL 和请求头 PUT 原始二进制，检查 HTTP 201 和大小。只使用返回的固件 URL，勿在聊天里输出临时授权信息。
> 若当前处于 App 模式，调用 bootloader_enter。等 devices_get 返回 online=true、info.role=bootloader，核对 app 分区容量。调用 ota_install，kind 为 app，url 为刚才上传的固件地址。用 ota_get 检查对应 command_id、succeeded、镜像大小和 SHA-256。请求结果不明时先查原指令，不要重复提交。
> 等设备重新上线，用 devices_get 核对新 process_id、info.role=app 和目标版本。若成功安装后仍停留在 Bootloader，再调用 bootloader_exit。检查 logs_read 的 phone.ready、phone.bench 和 phone.change。不要重置设备、擦除数据或调整分区。

## 真机验收

1. 设备页打开该板子的网页控制台，点「局域网直连」。电脑和 iPhone 都要能通过受信任的局域网访问板子。每次重启后重新进入直连。
2. iPhone 配对 **Stamp Mouse**。在「设置 → 辅助功能 → 缩放」开启缩放并保持 **1×**。控制中心的「屏幕镜像」选择 **Stamp P4X**。确认蓝牙和投屏来自同一部手机。
3. 在 iPhone 上用 Safari 打开控制台显示的 `http://<板子局域网 IP>/probe`，竖屏、网页缩放 100%。看到两排彩条后，在电脑点「测试 100 点」。保持两个页面在前台，测试期间不要碰手机。
4. 目标是 100 次按下与抬起均收到，无意外触点，P95 相对误差 ≤ 1 pt。若中断，先保留两个页面，在控制台查看原因和「继续测试」。测试会扣除 Safari 顶栏的固定偏移，系统控件、边缘和其他方向还需单独验证。

更多协议、测试命令和许可说明见 [README](README.md) 与 [测试记录](TESTS.md)。
