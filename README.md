# Y115 R1 · USB 切换板

用 CH552G 控制继电器，在断开、数据、充电三个档位之间切换。控制口提供 CDC 串口与只读 HID 状态。0.4.0 另支持两路独立的辅助继电器定时动作。

**这是首版 74 × 60 mm 的台架固件和离线测试。** 先在电脑上运行验证，全部命令都不会烧录、切换继电器或访问 USB 设备。

## 在干净目录复现

在 macOS 测试，主机测试需要 Clang 和 AddressSanitizer、UndefinedBehaviorSanitizer。完整构建还需要 Python 3.9+、SDCC 4.6.0 #16555 及其工具 makebin、packihx 和 uCsim 的 s51。将这些工具加入 PATH。没有打包厂商 SDK、第三方头文件、预编译工具链或烧录程序。

~~~sh
./build.sh host
python3 -B -m unittest -v test_status
./build.sh all
~~~

第一步用原固件逻辑在主机上模拟 USB、引脚和时钟，包含 1,000 组双通道序列。完整构建会重复编译两次、对比 IHX，检查向量表、DMA、XRAM、14 KiB 代码区和 USB 描述符，最后在 s51 中执行编译出的 8051 指令。模拟器中的外设应答和时间为注入值。

参考构建为 9,061 字节。下列摘要对应原型 02，变更 USB 身份或工具链后应重新建立基准。

~~~text
af55b821aa1e42bcc5284565b88398e8a02958a91aa92f0794f3f92390185e02
~~~

## 读一条控制回执

接入实物前先断开业务负载，核对板号、跳线、供电和控制口。不要用跳帽硬拉 MCU 正在驱动的引脚。只读查询从 VER、CAPS、STATUS 开始。串口 115200 8N1，逐行发送，等待完整回复。详见 [CDC 协议](USB-CDC.txt)。

~~~sh
echo 'OK STATUS mode=OFF ctl=MCU target=OFF busy=0 en=0 sel=0 conflict=0 usb_cfg=1 phase=0 saved=OFF' | python3 tools/status.py OFF
~~~

这个离线检查器只判断所给单行的主路状态是否一致，无法识别过期回执。选路前必须等主路稳定断开。USB 的 OFF 和 AUX ALL OFF 分开控制。0.4.0 会记忆主档位，冷启动不能视作可靠断开。AUX 序列不写入持久存储。出现 ERR SAVE、控制冲突或计时异常时，先停测并从物理上隔离负载。

## 已验证的范围

| 验证层 | 结果 | 留待验证 |
| --- | --- | --- |
| 0.4.0 主机模拟 | 13,327 项断言通过 | 机械动作、电源和时序 |
| 0.4.0 指令模拟 | 53 项 DMA/HID 缓冲检查通过 | 真实 USB 物理层及 Data Flash |
| 原型板 0.4.0 | 两次写入有双校验回执 | 两路辅助继电器的实测输出 |
| 旧版 0.3.0 双板 | 4,000 次控制指令和回读成功 | 另一次串联业务端点枚举 0/3，连续数据传输尚未通过 |

推荐用一个低价值测试端点依次对比直连、第一块单板、第二块单板、双板串联。每步分别记录移除、新枚举、传输内容一致性和断电恢复。不要用控制成功率替代 USB 传输成功率。

R1 的业务口共地，充电口 J3 不走数据，J2/J3/J4 各自把两根 CC 并在一起。本项目没有验证双源切换、PD、高功率、USB-C 合规性或 480 Mb/s 性能。初测只用一个来源，J3 留空。不要接入两路带电电源尝试复现。描述符里的 VID/PID 和逻辑编号只用于复现实验，发行自己的设备需使用获授权的 USB 身份和唯一序号。

## 源码

- [main.c](main.c) 管理 CDC/HID 和中断，[ch552_r1.h](ch552_r1.h) 只定义本工程用到的寄存器和 USB 请求字段。
- [switch.h](switch.h) 控制先断后合，[route_store.h](route_store.h) 保存档位，[aux.h](aux.h) 管理辅助动作。
- [test/bench.c](test/bench.c) 覆盖主机状态机，[test/ucsim.py](test/ucsim.py) 验证指令执行，[test/verify_image.py](test/verify_image.py) 检查构建产物。

[MIT](LICENSE) 适用于本仓库的软件及随附文档。硬件设计另行发布。
