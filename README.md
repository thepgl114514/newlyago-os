<div align="center">

<img src="assets/trying-logo.jpg" width="180" alt="TRYING">

# Newlyago OS

**从引导扇区开始，自己写一个能启动、能联网、能上网、能玩扫雷的操作系统。**

x86 / x86-64 · 双内核线 · 全部源码开源 · 欢迎社区共建

[![License: MIT](https://img.shields.io/badge/License-MIT-2ea44f.svg)](LICENSE)
[![Version](https://img.shields.io/badge/version-4.5.5-0078d4.svg)](#版本)
[![Kernel](https://img.shields.io/badge/kernel-x86--64%20long%20mode-orange.svg)](#技术栈)
[![AI](https://img.shields.io/badge/AI-assisted-8a2be2.svg)](#关于-ai-参与)

</div>

---

> **本项目属于 TRYING 产品系列。**
> TRYING MORE INTERESTING —— 试着做点更有意思的事。

---

## 目录

* [这是什么](#这是什么)
* [先看效果](#先看效果)
* [能力总览](#能力总览)
* [仓库结构](#仓库结构)
* [快速开始](#快速开始)
* [并序构建](#并序构建)
* [Shell 模块](#shell-模块)
* [扩展功能模块](#扩展功能模块)
* [技术细节](#技术细节)
* [版本演进](#版本演进)
* [已知限制](#已知限制)
* [参与开发](#参与开发)
* [关于 AI 参与](#关于-ai-参与)
* [赞赏码](#赞赏码)
* [许可证](#许可证)

---

## 这是什么

Newlyago OS 是一个**从零开始**的操作系统：

* 引导扇区是自己写的（512 字节，手写机器码级别的汇编）；
* 保护模式 / 长模式切换是自己写的（页表、GDT、TSS、IDT）；
* 内核是 C 写的（无 libc，自己实现内存拷贝、字符串、格式化）；
* 驱动是自己写的（VBE 显卡、PS/2 键盘鼠标、RTL8139 网卡）；
* 协议栈是自己写的（ARP / IP / ICMP / UDP / DNS / TCP / HTTP）；
* 桌面、浏览器、记事本、扫雷、JavaScript 解释器、密码学算法，全部在内核里。

它不是 Linux 发行版，不是某个内核的魔改，也不是跑在模拟器里的玩具脚本——
它是一个 **1.44 MB 的软盘镜像**，写进 U 盘就能在真实 PC 上启动。

| 项 | 数值 |
|---|---|
| 镜像大小 | 1,474,560 字节（标准 1.44 MB 软盘） |
| 引导扇区 | 512 字节 |
| 64 位内核 | 约 70 KB（C 编译产物） |
| 内存需求 | 8 MB 起，推荐 128 MB |
| 显示 | VBE 2.0+，1024×768×16（自动回退 800×600 / 640×480） |
| 输入 | PS/2 键盘、PS/2 鼠标 |
| 网络 | RTL8139（QEMU 默认网卡） |

---

## 先看效果

### Win10 风格桌面

<img src="screenshots/39-win10-desktop.png" width="720">

底部任务栏、左下开始菜单、圆角面板、桌面图标（笔记 / 终端 / 扫雷）。

### 开始菜单

<img src="screenshots/40-win10-start-menu.png" width="720">

### 扫雷

<img src="screenshots/42-win10-mines.png" width="500">

9×9 棋盘、10 个雷、左键翻开（空白自动扩散）、右键插旗、`R` 重开。

### 媒体播放器

<img src="screenshots/44-player.png" width="720">

支持查看 BMP 图片、按帧播放动画（`anim00.bmp`、`anim01.bmp`…）、
`space` 播放/暂停、`n`/`p` 切帧、`+`/`-` 调帧率。

> 当前限制：大文件的 HTTP 传输会中断（内核 TCP 没有重传与窗口协商），
> 详见"已知限制"。

> **实测结论（4.5.5）**：浏览器能完整取回单段响应（如 694 字节的测试页，
> 状态行显示 `HTTP 200 body 694 B`）；超过一个 MSS 的响应会在首段之后停滞，
> 因此播放器目前只能显示极小的 BMP。根因已定位在接收方向（ACK 未被接受或
> RX 环回绕处理），不是播放器逻辑。修复计划见 `docs/ROADMAP-4X.md`。


### 记事本

<img src="screenshots/41-win10-notes.png" width="720">

### 浏览器渲染网页

<img src="screenshots/29-x64-start-browser.png" width="720">

内核自己发 TCP、自己说 HTTP、自己解析 HTML，然后画到屏幕上。

### 页面里的 JavaScript 真的会执行

<img src="screenshots/35-x64-js-functions.png" width="720">

```js
function add(a, b) { return a + b; }
function twice(x) { return add(x, x); }
add(3, 4)      // 7
twice(10)      // 20
```

### Shell

<img src="screenshots/32-x64-commands.png" width="720">

### 权限模型

<img src="screenshots/33-x64-permissions.png" width="720">

ring-3 程序以 `uid 1000 / gid 100` 运行，能读 world-readable 文件，
读 root-only 文件被拒绝。

---

## 能力总览

### 内核

- 自写引导扇区：EDD/LBA 读盘、双系统菜单
- 实模式 → VBE 设模式 → 长模式
- 4 级页表（PML4/PDPT/PD，2 MiB 页，恒等映射 1 GiB）
- GDT / TSS / IDT / 8259 / PIT 100 Hz
- 抢占式调度
- `int 0x80` 系统调用（11 个）
- ELF64 加载器（自写，不用 objcopy）
- ring-3 用户态 + 用户指针校验
- ramdisk 只读文件系统 + `uid/gid/mode` 权限检查

### 图形

- VBE 1024×768×16，自动回退
- 8×16 点阵字模二倍放大，中文 12×12 子集字模
- 圆角面板、任务栏、开始菜单
- 桌面图标、鼠标光标（背景保存/还原）
- 四个应用：控制台 / 浏览器 / 笔记 / 扫雷

### 网络

- PCI 枚举、RTL8139 收发
- ARP、ICMP ping、UDP、DNS（A 记录）
- TCP 单连接（握手/数据/FIN）
- HTTP GET、状态码解析
- HTML → 文本渲染（块级换行、实体解码、自动换行）

### JavaScript（子集解释器）

变量、数字、字符串、`+ - * /`、比较、`if/else`、`for`、`while`、`+=`、
**用户函数（参数 / return / 嵌套调用）**、`document.write`、`//` 注释。

### 密码学

| 算法 | 验证 |
|---|---|
| SHA-256 | FIPS 180-4 向量 |
| AES-128 加密/解密 | FIPS-197 附录 C |
| HMAC-SHA256 | RFC 4231 |
| 2048 位模幂 | 与 Python `pow()` 逐字节比对 |

验证输出存档在 `docs/crypto-vectors.txt`。

---

## 仓库结构

```
.
├── assets/                  TRYING 图标、赞赏码
├── shell/                   ★ 黑框 Shell（独立模块）
│   ├── README.md            Shell 设计、命令表、扩展指南
│   └── SOURCE-MAP.md        源码索引：每个命令对应哪一行
├── system/                  ★ 系统与扩展功能（完整源码）
│   ├── src64/               64 位内核线
│   │   ├── boot64.asm       512 字节引导扇区
│   │   ├── stub.asm         实模式 → 长模式
│   │   ├── kernel64.c       全部内核（约 4000 行）
│   │   ├── font8x16.h       ASCII 点阵字模
│   │   ├── font_cn.h        中文子集字模（204 字）
│   │   └── user/init.c      ring-3 示例程序
│   ├── src/                 32 位内核线（汇编）
│   ├── tools/               字模生成、QEMU 测试脚本
│   ├── installer/           启动盘制作
│   └── vm/                  虚拟机启动脚本
├── docs/                    架构、功能、交接、路线图
├── screenshots/             实机截图
├── build.ps1                并序构建（32 位 + 64 位）
├── LICENSE                  MIT
└── README.md                本文件
```

**为什么 Shell 单独放？**
Shell 是这个系统的入口，也是最容易被单独移植或替换的一层。
把它独立成模块，方便：

* 只想要一个能跑的裸机 Shell 的人，直接看 `shell/`；
* 想换掉 Shell、换成自己的命令行的人，知道要动哪里；
* 社区想给 Shell 加命令的人，不用先读懂整个内核。

Shell 的**实现代码**在 `system/src64/kernel64.c` 里（`ui_exec` / `ui_shell`），
`shell/SOURCE-MAP.md` 给出了精确的定位，`shell/README.md` 说明了命令协议。

---

## 快速开始

```bash
git clone https://github.com/thepgl114514/newlyago-os.git
cd newlyago-os
```

### 方式一：QEMU（推荐，零风险）

```powershell
# 1. 安装 QEMU
winget install SoftwareFreedomConservancy.QEMU

# 2. 构建镜像
cd system
python src64\build64.py

# 3. 启动
qemu-system-x86_64 -drive file=build\newlyago-4.4.0-x64.img,format=raw,if=ide `
  -netdev user,id=net0 -device rtl8139,netdev=net0 `
  -m 128 -vga std
```

进入后：`Esc` 或点 `Start` 打开开始菜单，`Tab` 切换应用，输入 `manual` 看命令。

### 方式二：真实 PC / U 盘

> **警告：写盘会清空整块 U 盘。**

```powershell
# 以管理员身份运行
cd system\installer
python Newlyago-DiskMaker.py list      # 找到 U 盘的磁盘号
python Newlyago-DiskMaker.py write 1   # 写入
python Newlyago-DiskMaker.py verify 1  # 校验 0xAA55
```

目标机需要 **Legacy/CSM 启动**（暂不支持 UEFI）。

### 依赖

* NASM（`system/tools/nasm` 可自带）
* LLVM（`clang` / `ld.lld`）
* Python 3.8+
* Pillow（只在重新生成字模时需要）

---

## 并序构建

`build.ps1` 会**并行**构建 32 位与 64 位两条内核线，并汇总结果：

```powershell
.\build.ps1              # 并行构建两条线
.\build.ps1 -Only 64     # 只构建 64 位
.\build.ps1 -Only 32     # 只构建 32 位
.\build.ps1 -Clean       # 先清理 build 目录
```

两条线互不依赖，并行可以把总耗时压到接近单条线的时间。
脚本用 `Start-Job` 起两个后台任务，最后检查每个产物的大小与扇区 0 的 `0xAA55`。

---

## Shell 模块

详见 [`shell/README.md`](shell/README.md)。命令一览：

| 命令 | 作用 |
|---|---|
| `help` / `manual` | 命令简表 / 详细用法 |
| `ls` / `ls -l` | 列出 ramdisk 文件 / 带权限 |
| `cat <file>` | 打印文本文件 |
| `id` / `whoami` | 当前 uid / gid |
| `ip` | MAC、IP、网关、DNS |
| `ping <ip>` | ICMP echo |
| `dns <name>` | 域名解析 |
| `sha <text>` | SHA-256 |
| `hmac <k> <m>` | HMAC-SHA256 |
| `aes <k32> <p32>` | AES-128 单块 |
| `modexp_test` | 2048 位模幂自测 |
| `lang zh\|en` | 中英文界面切换 |
| `web` | 切到浏览器 |
| `<地址>` | 取网页 |
| `<词>` | 搜索 ramdisk 文档 |
| `run` | 启动 ring-3 程序 |
| `clear` / `reboot` | 清屏 / 重启 |

---

## 扩展功能模块

`system/` 下除 Shell 外的部分：

| 模块 | 位置 | 说明 |
|---|---|---|
| 桌面 | `kernel64.c` → `ui_draw` | 任务栏、开始菜单、图标、五个应用 |
| 浏览器 | `ui_fetch` / `html_render` | TCP + HTTP + HTML→文本 + BMP |
| JavaScript | `js_*` | 词法、表达式、语句、函数调用 |
| 扫雷 | `ms_*` | 棋盘、布雷、扩散、胜负 |
| 播放器 | `player_*` / `asset_fetch` | BMP 查看、逐帧动画、HUD |
| 笔记 | `note_*` | 多行可编辑缓冲 |
| 网络栈 | `net_*` / `tcp_*` / `dns_*` | ARP/ICMP/UDP/DNS/TCP |
| 密码学 | `sha256` / `aes_*` / `hmac_sha256` / `bn_*` | 已对公开向量验证 |
| 权限 | `vfs_open` / `cur_uid` | uid/gid/mode 检查 |

---

## 技术细节

### 内存布局

| 区域 | 地址 |
|---|---|
| 引导扇区 | 扇区 0 |
| 内核（200 KiB） | 0x10000 |
| C 内核链接地址 | 0x11000 |
| 页表 | 0x1000 / 0x2000 / 0x3000 / 0x4000 |
| 用户代码 / 栈 | 0x400000 / 0x600000-0x7FFFFF |
| RX / TX / 收包 / HTTP | 0x800000 / 0x810000 / 0x820000 / 0x900000 |

### 容易踩的坑（写给想改代码的人）

1. `ORG 0x10000` 且 `DS=0`：16 位偏移访问不到 `0x10xxx`，必须 `[cs:label - 0x10000]`。
2. 远跳要显式 32 位：`db 0x66,0xEA; dd long_mode; dw 0x08`。
3. 用户选择子是 `0x1B`（代码）/ `0x23`（数据）。
4. U/S 位在 PML4、PDPT、PD 三级都要设。
5. RTL8139 的 RX 记录头是**小端**，ISR 是 16 位寄存器。
6. 外网目标要 ARP **网关**，不是目标本身。
7. VESA 1024×768×16 的模式号是 `0x117`；`INT 10h/4F01` 会改 CX。
8. 任务栏必须最后画，否则被应用覆盖。

---

## 版本演进

| 版本 | 里程碑 |
|---|---|
| 1.1.0 / 1.2.0 | 32 位文本内核、FlashShell、多语言、GUI、网络 |
| 2.2.1 | 32 位图形桌面、浏览器、Notes、安装器 |
| 3.0.0 | 64 位重写：长模式、分页、ring3、ELF、VFS |
| 3.2.x | 网络七连修（ARP/ICMP/TCP） |
| 3.3.x | 1024×768、字模、滚动 |
| 3.4.x | TCP/HTTP/HTML 渲染 |
| 3.5.x | 全文搜索、DNS |
| 3.7.x–3.8.x | 桌面、开始菜单、BMP |
| 3.9.x–3.10.x | JavaScript 子集、Linux 风格命令 |
| 3.11.x | uid/gid 权限、指针校验 |
| 4.0.x–4.1.x | JS 函数、SHA-256 / AES-128 / HMAC |
| 4.2.x | 2048 位模幂 |
| 4.3.x | Win10 风格桌面、笔记、扫雷 |
| **4.4.0** | **中文界面（UTF-8 + 子集字模 + `lang`）** |

---

## 已知限制

不隐瞒：

| 限制 | 说明 |
|---|---|
| 无 TLS | 打不开 https 站点 |
| 无完整 JS 引擎 | 现代前端框架跑不了 |
| 无 CSS 布局 | 只有文本流 |
| 无 JPEG/PNG | 只支持未压缩 BMP |
| 无 gzip | 服务器压缩的响应解不了 |
| 无多进程 | 没有 fork/线程 |
| 无可写文件系统 | ramdisk 只读 |
| 无磁盘/USB 驱动 | 驱动未实现 |
| 中文是子集字模 | 仅覆盖界面用字（204 字） |
| TCP 无重传 | 大响应（>1 段）会截断，图片/视频传输不可靠 |

---

## 参与开发

**非常欢迎。** 见 [CONTRIBUTING.md](CONTRIBUTING.md)。

优先级从高到低：

1. 修 bug（BMP 渲染回归、DNS 重试、长输入截断）
2. HTTP 兼容性（chunked、Content-Length、301/302）
3. inflate（同时解锁 gzip 与 PNG）
4. JavaScript 扩展（数组、字符串方法、`Math`）
5. TLS（先做记录层）
6. 更多中文（扩充 `tools/genfont_cn.py` 的字表）

提 PR 前请先开 issue 说明意图，避免重复劳动。

---

## 关于 AI 参与

**本说明书由 AI 写出。**

本项目的开发过程中有 AI 深度参与：架构设计、代码编写、调试、文档撰写，
都有 AI 的贡献。AI 会犯错——事实上这个项目里就有过 AI 把源码改坏、
又一点点修回来的经历。

**任何不对的地方（代码、文档、示意图、说法），请联系作者修正。**
我们不做"AI 生成所以免责"的声明，只做"发现问题就改"的承诺。

---

## 赞赏码

<div align="center">

<img src="assets/reward-qr.jpg" width="300" alt="赞赏码">

</div>

**因为本项目有 AI 参与，且为无盈利性公益项目，故设此赞赏码用于补贴 Token 费用。赞赏码本意为回归成本，所以仅设 1 至 6 元小额赞赏。在确保自身经济实力的情况下进行赞助。**

> 不赞赏完全不影响使用。项目全部源码以 MIT 协议开源，永久免费。

---

## 许可证

[MIT](LICENSE) © Newlyago / TRYING

你可以自由使用、修改、分发、商用，只需保留版权声明。
