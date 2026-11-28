# Shell 模块（黑框 Shell）

Newlyago 的 Shell 是系统里**唯一一直可见的入口**：一块黑底、绿字提示符 `flash> ` 的
文本界面。它可以单独理解、单独移植，也可以被替换掉。

---

## 它是什么

```
+--------------------------------------------------+
| flash> help                                      |
| commands:                                        |
|   help            this list                      |
|   ls              ramdisk files                  |
|   ...                                            |
| flash> _                                         |
+--------------------------------------------------+
```

* **输入**：PS/2 键盘 → 环形缓冲 → 行编辑（可退格）
* **执行**：`ui_exec()` 按前缀匹配命令
* **输出**：追加到内核里的文本行缓冲，再整体重绘
* **位置**：内核内（ring 0），不是用户态进程

## 为什么单独成模块

1. 想移植 Shell 到别的裸机项目，只需要看这一个目录 + 源码索引；
2. 想换掉 Shell，知道边界在哪（`ui_exec` / `ui_shell` 两个函数）；
3. 想加命令，不用读懂桌面和网络。

---

## 命令表

| 命令 | 语法 | 作用 |
|---|---|---|
| `help` | `help` | 命令简表 |
| `manual` | `manual` | 每条命令的详细用法（系统内置说明书） |
| `ls` | `ls` | 列出 ramdisk 文件与大小 |
| `ls -l` | `ls -l` | 带权限位与属主 |
| `cat` | `cat <file>` | 打印文本文件（二进制会拒绝） |
| `id` | `id` | 当前 uid / gid |
| `whoami` | `whoami` | `root` / `user` |
| `ip` | `ip` | MAC、IP、网关、DNS |
| `ping` | `ping <ip>` | ICMP echo |
| `dns` | `dns <name>` | 解析 A 记录 |
| `sha` | `sha <text>` | SHA-256 |
| `hmac` | `hmac <key> <msg>` | HMAC-SHA256 |
| `aes` | `aes <32hex key> <32hex plain>` | AES-128 单块加密 |
| `modexp_test` | `modexp_test` | 2048 位模幂自测 |
| `lang` | `lang zh` / `lang en` | 中英文界面切换 |
| `web` | `web` | 切到浏览器应用 |
| （地址） | `10.0.2.2:8080/test.html` | 取网页 |
| （词） | `tcp http` | 搜索 ramdisk 文档 |
| `run` | `run` | 启动 ring-3 ELF |
| `clear` | `clear` | 清屏 |
| `reboot` | `reboot` | 重启 |

**判定规则**：命令按前缀匹配；不含空格且带 `.` 或 `:` 的单个词视为地址，
其余视为搜索词。

---

## 加一条新命令

1. 在 `kernel64.c` 的 `ui_exec()` 里加一个 `if (str_pref(cmd, "yourcmd", 7)) { ... }`
2. 用 `ui_add("...")` 输出，用 `ui_draw()` 重绘
3. 在 `manual` 分支里补一行说明
4. 重新构建：`python system/src64/build64.py`

注意：判断顺序很重要。`str_pref(cmd, "modexp", 6)` 会匹配 `modexp_test`，
所以**更长的命令要放在前面**（这个坑本项目踩过）。

---

## 移植 Shell 需要什么

| 依赖 | 说明 |
|---|---|
| 键盘输入 | 一个返回 ASCII 的阻塞/轮询接口 |
| 文本输出 | 一个能画字符的函数（本项目用 8×16 点阵二倍放大） |
| 内存 | 文本行缓冲 + 行编辑缓冲 |
| 可选 | 文件系统、网络、密码学命令 |

最小移植只需要"读一个字符 + 画一个字符"，其余命令可以按需裁剪。

---

## 源码索引

见 [SOURCE-MAP.md](SOURCE-MAP.md)，那里列出了每个函数的**准确行号**。
