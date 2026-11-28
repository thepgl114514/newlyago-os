# Newlyago 命令手册（1.2.0）

在提示符 `newlyago>` 下输入命令。命令名是英文，**说明文字**跟随
`lang` 选择的语言（en / fr / de / zh）。

`help` 列出全部命令（按当前语言解释），`help <命令>` 解释单条。

## 基本命令

| 命令 | 作用 |
|---|---|
| `help [命令]` | 列出全部命令，或解释某一条 |
| `lang [en\|fr\|de\|zh]` | 查看或切换显示语言 |
| `ver` | 显示系统版本号 |
| `about` | 关于 Newlyago |
| `clear` | 清空屏幕 |
| `echo <文本>` | 输出文本 |
| `mem` | 显示内存容量 |
| `cpuinfo` | CPU 厂商、型号、系列/步进、特性位（CPUID） |
| `time` | 读取 CMOS RTC 显示日期时间 |
| `uptime` | 系统已运行时间 |
| `ls` | 列出内置文件 |
| `type <文件>` | 显示内置文件内容 |
| `browse [页面]` | 简易浏览器：home、cmds、langs、about |
| `color <前景> <背景>` | 文字颜色 0–15 |
| `install` | 说明如何安装到硬盘 |
| `reboot` / `halt` | 重启 / 停机 |

## 1.2.0 新增命令

| 命令 | 作用 |
|---|---|
| `ip [地址 网关 DNS]` | 查看或设置网络配置（MAC/IP/网关/DNS） |
| `ping <主机或IP>` | 发送 ICMP 回显请求并显示往返时间 |
| `dns <域名>` | 用 DNS 把域名解析成 IPv4 地址 |
| `wget <主机>[/路径]` | 通过 HTTP/1.0 下载网页并显示正文 |
| `mouse [on\|off]` | 显示或隐藏鼠标光标（不带参数为切换） |
| `sysinfo` | 系统、内核、驱动、网络总览 |

## 示例

```
newlyago> ip
NIC: RTL8139
MAC address: 52:54:00:12:34:56
IP address: 10.0.2.15
Gateway: 10.0.2.2
DNS server: 10.0.2.3

newlyago> ping 10.0.2.2
PING 10.0.2.2
reply from 10.0.2.2 time=0 ms

newlyago> sysinfo
Newlyago OS 1.2.0  (x86/x64)
Kernel: 32-bit protected mode, flat GDT
Drivers: VGA, PS/2 kbd, PS/2 mouse, PIT, RTC, CPUID, RTL8139
Network: ARP IPv4 ICMP UDP DNS TCP HTTP
Memory: 65408 KB

newlyago> lang zh
语言已切换为中文。
newlyago> help
命令列表——用 help <命令> 查看详情：
  ...
```

## 浏览器按键

| 输入 | 动作 |
|---|---|
| `1`…`9` | 打开对应编号的链接 |
| `b` | 返回上一页 |
| `q` | 退出浏览器 |
| 页面名（`home`、`cmds`…） | 直接跳转 |

## 网络说明

* 虚拟机使用 QEMU user-mode NAT：客户机固定为 `10.0.2.15/24`，
  网关 `10.0.2.2`，DNS `10.0.2.3`。
* 真实机器上需要先在 `ip` 命令里设置与本机网络匹配的地址：
  `ip 192.168.1.50 192.168.1.1 192.168.1.1`（地址 网关 DNS）。
* 目前只支持 RTL8139 网卡。
