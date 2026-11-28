# Newlyago 使用手册（4.1.3）

本手册按"用户从开机到使用每个功能"的顺序写，所有命令都带示例。

---

## 1. 启动

### 1.1 用虚拟机体验

双击仓库根目录的 **`启动 Newlyago 虚拟机.bat`**，出现菜单：

```
[1] 64-bit kernel  (shell + browser)      ← 默认，自动选最新镜像
[2] 2.2.1  32-bit kernel  (graphical desktop)
[3] Install 2.2.1 to a virtual hard disk
[4] Check environment
```

直接回车（或输入 1）启动 64 位系统。需要 QEMU：
`winget install SoftwareFreedomConservancy.QEMU`。

### 1.2 启动菜单

QEMU 窗口出现 `Newlyago 4.1.3 (x86-64 kernel)` 后，有约 8 秒可选：

* `1` → 启动（也可以等它超时自动选 1）
* `2` → 安装到硬盘（仅 32 位线镜像有）

### 1.3 桌面

启动后看到：

* **顶部任务栏**：`Start`、`Console`、`Browser`
* **中部内容区**：当前应用
* **底部状态栏**：`desktop | console | browser` 与分辨率

---

## 2. 应用切换

| 操作 | 效果 |
|---|---|
| `Tab` | 在 Console 和 Browser 之间切换 |
| 鼠标点任务栏标签 | 切到该应用 |
| `Esc` 或点 `Start` | 打开开始菜单 |
| 菜单里 `Tab` / `↑↓` | 移动选择（当前只支持 Tab 循环） |
| 菜单里 `Enter` | 执行选中项 |
| 菜单里 `Esc` | 关闭菜单 |

开始菜单项目：Console / Browser / Search / Run ring-3 program / About Newlyago / Reboot。

---

## 3. Console（命令行）

提示符是 `flash> `。输入命令后回车。输入错误可以用 `Backspace` 删除。

输入 `manual` 可以随时看完整用法。

### 3.1 文件

| 命令 | 说明 | 示例 |
|---|---|---|
| `ls` | 列出 ramdisk 文件与大小 | `ls` |
| `ls -l` | 显示权限位与属主 | `ls -l` |
| `cat <文件>` | 打印文本文件 | `cat readme.txt` |
| `<词>` | 搜索 ramdisk 文档（词频排序） | `tcp http` |

ramdisk 里现有文件：`init`（ring3 程序）、`readme.txt`、`kernel.txt`、
`network.txt`、`mouse.txt`、`build.txt`。

### 3.2 身份与权限

| 命令 | 说明 |
|---|---|
| `id` | 显示 `uid=0 gid=0 (root)` |
| `whoami` | 显示 `root` |

权限模型：每个文件有 `uid/gid/mode`；`open()` 时 root 放行，否则按
owner / group / other 位判断。ring3 程序以 uid 1000、gid 100 运行，
读 `readme.txt`（other 可读）成功，读 `build.txt`（owner-only）被拒绝。

### 3.3 网络

| 命令 | 说明 | 示例 |
|---|---|---|
| `ip` | 显示 MAC / IP / 网关 / DNS | `ip` |
| `ping <ip>` | ICMP echo | `ping 10.0.2.2` |
| `dns <域名>` | 解析 A 记录 | `dns example.com` |

QEMU 用户网络下：本机 IP 10.0.2.15，网关 10.0.2.2，DNS 10.0.2.3。

### 3.4 网页

| 操作 | 说明 |
|---|---|
| `web` | 切到 Browser 应用 |
| `<地址>` | 取网页并在 Browser 里渲染 |
| `<词>` | 搜索（不是地址时按搜索处理） |

地址示例：`10.0.2.2:8080/test.html`、`10.0.2.2:8080/jsfunc.html`。

**本地测试服务器**（在主机上跑）：

```
cd C:\na_vm_tmp\www
python -m http.server 8080 --bind 127.0.0.1
```

客机访问 `10.0.2.2:8080/test.html`。

### 3.5 密码学

| 命令 | 说明 | 示例 |
|---|---|---|
| `sha <文本>` | SHA-256 | `sha abc` |
| `hmac <键> <消息>` | HMAC-SHA256 | `hmac key hello` |
| `aes <32hex键> <32hex明文>` | AES-128 单块加密 | `aes 000102...0f 0011...ff` |

`sha abc` 的正确输出（FIPS 向量）：
`ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad`

### 3.6 系统

| 命令 | 说明 |
|---|---|
| `status` | 分辨率、任务、网络栈、应用列表 |
| `run` | 启动 ring3 程序（进入后不回桌面） |
| `clear` | 清屏 |
| `reboot` | 重启 |
| `help` | 命令简表 |
| `manual` | 每条命令的用法 |

---

## 4. Browser（浏览器）

* 顶部是地址栏：`url:` 后面输入地址，回车取页。
* 下方是页面内容：标题、段落、列表会被渲染成文本行。
* 页面里的 `<script>` 会被**执行**（JS 子集）。
* 如果是 BMP 图片，会直接画在窗口里。

支持的 JS 子集：

```js
var a = 6;
var b = a * 2;
document.write("b = " + b);        // 变量、运算、字符串拼接
if (b > 10) { document.write("big"); }
for (var i = 1; i <= 3; i = i + 1) { document.write("i=" + i); }
function add(x, y) { return x + y; }   // 函数
document.write("<br>3+4=" + add(3, 4));
```

不支持：数组、对象、`while` 以外的大部分语法糖、DOM API、事件、JSON。

---

## 5. 32 位系统（2.2.1）

启动器菜单选 2。界面是 640×480 图形桌面：

* 顶部标题栏、底部状态栏
* 左侧 **Browser** 窗口：地址栏 + 页面
* 右侧 **New Super Notes**：带语法高亮的记事本，`RUN` 运行脚本
* `Tab` 切换焦点，`F2` 运行 Notes 脚本

命令行版（启动器把镜像当文本系统启动时）支持 23 条命令与四语言帮助，
可用 `lang` 切换中文/英文/法文/德文。

---

## 6. 制作启动 U 盘

**前提**：U 盘里的数据先备份。本机已把 F: 备份到
`E:\Newlyago-Backup-苏琪`（2286 个文件，11,402,038,668 字节）。

步骤：

1. 右键 **`制作启动U盘（管理员）.bat`** → 以管理员身份运行
2. 脚本会列出物理磁盘，USB 会被标 `<-- USB`
3. 输入要写入的磁盘号（例如 `1`）
4. 输入 `ERASE` 确认（会清空整块盘）
5. 完成后自动校验扇区 0 的 `0xAA55` 与引导代码

> 当前会话没有管理员权限，写盘未执行；工具已就绪，等用户提权后运行。

目标机需要 **Legacy/CSM 启动**（当前不支持 UEFI）。

---

## 7. 从源码构建

```
python src64\build64.py     # 64 位镜像 → build\newlyago-4.1.3-x64.img
python src\build.py         # 32 位镜像 → build\newlyago-2.2.1.img
```

依赖：NASM（`tools\nasm-2.16.03` 自带）、LLVM（clang / ld.lld）。
字模生成：`python tools\genfont2.py`（需要 Pillow 与系统字体）。

---

## 8. 常见问题

| 现象 | 原因 / 处理 |
|---|---|
| 双击 bat 一闪而过 | 缺 QEMU，或镜像不存在；先跑 `vm\Check-Environment.bat` |
| 启动后是黑底文字 | 正常（文本模式回退）；图形需要 VBE |
| 输入地址后没反应 | 检查本地 HTTP 服务是否在跑、地址是否为 `10.0.2.2:8080/...` |
| 取外网页面失败 | 本机出网 80 端口被封锁；HTTPS 未实现 |
| `run` 之后回不到桌面 | 已知限制，需重启 |
| 长命令输入被截断 | 自动化测试端的问题；手动输入正常 |
