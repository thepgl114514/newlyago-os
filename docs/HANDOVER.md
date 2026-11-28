# Newlyago 交付与交接文档（HANDOVER）

> 目的：上下文耗尽后，任何人（或任何模型）读这一份就能接手。
> 记录当前状态、如何构建运行、代码在哪、做了什么取舍、还有哪些坑。

最后更新：**4.3.2**（2026-11-22）

---

## 1. 这是什么

一个从引导扇区开始自建的 x86 / x86-64 操作系统：

| 线 | 版本 | 形态 | 状态 |
|---|---|---|---|
| 64 位（主线） | **4.3.2** | 长模式、分页、ring3、桌面、浏览器、JS 子集、**权限模型** | 可跑，持续开发 |
| 32 位（保留） | 2.2.1 | 保护模式、文本内核、图形桌面、安装器 | 稳定，不再加功能 |

镜像：`build\newlyago-4.3.2-x64.img`（1,474,560 字节）、`build\newlyago-2.2.1.img`

---

## 2. 五分钟上手

```
双击 启动 Newlyago 虚拟机.bat   → 菜单选 1（自动选最新 64 位镜像）
```

* `Esc` 或点 **Start** 打开开始菜单；`Tab` 在 Console / Browser 间切换。
* Console 里 `help` 看命令；`run` 启动 ring3 程序；输入地址取网页。
* 构建：`python src64\build64.py`（需 NASM + LLVM）

---

## 3. 代码地图

| 文件 | 作用 |
|---|---|
| `src64/boot64.asm` | 512 B 引导扇区：菜单、EDD 读盘、加载 400 扇区到 0x10000 |
| `src64/stub.asm` | 实模式 → VBE → 长模式（页表 0x1000/0x2000/0x3000/0x4000），跳 0x11000 |
| `src64/kernel64.c` | **全部内核**（约 2600 行，单文件） |
| `src64/linker.ld` | 链接 0x11000，`kmain` 固定段首 |
| `src64/elf2bin.py` | ELF→flat（替代 objcopy） |
| `src64/user/init.c` | ring3 示例程序 |
| `src64/build64.py` | 构建 + 生成 `ramdisk.h` + 拼镜像 |
| `src/boot.asm` `kernel.asm` `gui.asm` `net.asm` `install.asm` | 32 位线 |
| `tools/genfont.py` `genfont2.py` | 字模生成 |
| `tools/vmtest.py` | QEMU HMP 测试（dump/key/type/cmd） |
| `installer/Newlyago-DiskMaker.py` | 写启动盘（需管理员） |

**布局常量（改一处要同步三处：boot64.asm / build64.py / install.asm）**

| 项 | 值 |
|---|---|
| 引导扇区 | 扇区 0 |
| 内核 | 扇区 1..400（200 KiB）→ 0x10000 |
| C 内核链接地址 | 0x11000 |
| 安装器 | 扇区 401..404 |
| 用户代码 / 栈 | 0x400000 / 0x600000-0x7FFFFF |
| RX / TX / 收包 / HTTP 缓冲 | 0x800000 / 0x810000 / 0x820000 / 0x900000(128K) |

---

## 4. 已实现能力

**内核**：长模式、2 MiB 分页、GDT/TSS/IDT、8259+PIT 100 Hz、抢占调度、
`int 0x80` 11 个系统调用、ELF64 加载、ramdisk VFS、**uid/gid 权限检查**、
**用户指针校验**。

**图形**：1024×768×16（回退 800×600/640×480）、16×32 字模、控制台滚动、
任务栏、开始菜单、Console/Browser 双应用、鼠标光标合成。

**网络**：PCI、RTL8139、ARP、ICMP、UDP、DNS、TCP、HTTP GET、HTML→文本、BMP。

**JS 子集**：变量、数字/字符串、`+ - * /`、比较、`if/else`、`for`、`while`、
`+=`、用户函数（参数/return/嵌套调用）、`document.write`、`//` 注释。

**命令**：`help ls ls-l cat id whoami ip ping dns status sha web run clear reboot`。

**密码学**：SHA-256 已实现并用 FIPS 向量验证（`sha abc`）；HMAC/AES/bignum/TLS 未做。

**权限（3.11.0 新增）**

* `struct task` 带 `uid/gid`；ramdisk 文件带 `uid/gid/mode`。
* `open()` 检查：root 直接放行；否则 owner 位 / group 位 / other 位任一命中。
* ring3 程序以 uid 1000 / gid 100 运行；`readme.txt`（other 可读）能打开，
  `build.txt`（owner-only，属主 root）被拒绝。
* 实测输出见 `docs/screenshots/33-x64-permissions.png`：
  `[user] open(build.txt) denied by permissions`。

**隔离**：内核/用户 U/S 位隔离；系统调用对用户指针做范围校验
（必须落在 0x400000-0x800000，否则返回 -1）。

---

## 5. 关键实现细节（接手必读）

1. **ORG 0x10000 + DS=0**：16 位偏移访问不到 0x10xxx → `lgdt [cs:gdt64_ptr-0x10000]`。
2. **远跳显式 32 位**：`db 0x66,0xEA; dd long_mode; dw 0x08`。
3. **用户选择子**：CS=0x1B、SS=0x23（GDT 3/4）。0x33/0x2B 指向 TSS，立刻异常。
4. **U/S 三级都设**：PML4/PDPT/PD 任一 supervisor → ring3 #PF；改完重载 CR3。
5. **调度只切 `n_tasks` 个**：`cur_task ^ 1` 曾切到未初始化 task[1] → 三重故障。
6. **RTL8139**：ISR 16 位读；RX 记录头小端；TSD bit13=0；CAPR 初值 `(0-16)&8191`。
7. **外网要 ARP 网关**（slirp 只应答 10.0.2.2）。
8. **VESA**：1024×768×16=0x117、800×600×16=0x114；4F01 会改 CX，设模式前重载。
9. **桌面绘制顺序**：任务栏/菜单最后画。
10. **ramdisk 是构建产物**（`build/ramdisk.h`），改了要重跑 build64.py。
11. **ring3 帧要现建**：`run` 之前重建 iretq 帧（boot 时的帧会被后续活动破坏）。

---

## 6. 测试方法

```
qemu-system-x86_64 -drive file=build\newlyago-4.3.2-x64.img,format=raw,if=ide \
  -netdev user,id=net0 -device rtl8139,netdev=net0 -m 128 -vga std \
  -monitor tcp:127.0.0.1:4445,server,nowait -display none -serial file:C:\na_vm_tmp\s64.log
```

`python tools\vmtest.py C:\na_vm_tmp dump|key|type ...`

本地 HTTP：`python -m http.server 8080 --bind 127.0.0.1`，客机访问 `10.0.2.2:8080/...`。

---

## 7. 已知缺陷

| # | 缺陷 | 位置 |
|---|---|---|
| 2 | BMP 在 3.8+ 回归（3.7.3 可用） | `ui_fetch` 正文定位 |
| 3 | DNS 偶发失败（无重试） | `dns_resolve` |
| 4 | 无 chunked / Content-Length / 301 | `ui_fetch` |
| 5 | ring3 程序进入后不回桌面（无 exit 回内核） | `sys_call` case 2 |
| 6 | 用户态版本字符串仍写 3.2.8 | `user/init.c` |

---

## 8. 明确不做

完整 JS 引擎（V8 级）、CSS 布局引擎、浏览器内核、HTTPS/TLS、
多进程/fork/线程/信号、可写文件系统、磁盘/USB 驱动、SMP、包管理器、桌面环境。

---

## 9. 版本历史

| 版本 | 里程碑 |
|---|---|
| 1.1.0 / 1.2.0 | 32 位文本内核、FlashShell、多语言、GUI、网络 |
| 2.2.1 | 32 位图形桌面、浏览器、Notes、安装器 |
| 3.0.0 | 64 位重写：长模式、分页、ring3、ELF、VFS |
| 3.1.0 → 3.2.8 | 分辨率、鼠标键盘、网络（7 个 bug 修复） |
| 3.3.x | 1024×768、字体、滚动 |
| 3.4.x | TCP/HTTP/HTML 渲染、Shift、命令行 |
| 3.5.x | 全文搜索、启动器修复、DNS |
| 3.7.x → 3.8.x | 桌面/开始菜单、BMP、Tab 缓冲修复 |
| 3.9.x | JS 子集、HTTP 状态码 |
| 3.10.x | Linux 命令、JS for 循环 |
| **3.11.x** | **uid/gid 权限、指针校验、JS while/+=** |

---

## 10. 接手建议

1. 修 JS for 累加缺陷（步进被执行两次）。
2. 修 BMP 回归。
3. HTTP：chunked + Content-Length + 301。
4. ring3 `exit` 返回内核（恢复 shell），才能做"多应用"。
5. 若要真隔离：每任务独立 PML4 + 切换 CR3；这需要先有 `exit`/`fork` 才有意义。
