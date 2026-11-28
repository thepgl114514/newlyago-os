# JavaScript 与 HTTP 的实现现状（3.10.1）

## 1. JavaScript：可运行的子集解释器（含 for 循环）

截图 `docs/screenshots/31-x64-js-loop.png` 的实际输出：

```
JS loop test
Counting with a for loop:
i = 1
i = 2
i = 3
i = 4
i = 5
sum = 21
Loop finished.
```

测试页：

```html
<script>
var sum = 0;
for (var i = 1; i <= 5; i = i + 1) {
  document.write("i = " + i + "<br>");
  sum = sum + i;
}
document.write("sum = " + sum);
</script>
```

循环次数与逐次输出正确（i = 1..5，共 5 次）。**已知缺陷**：累加结果是 21
而不是 15，说明步进/累加在一次迭代里被执行了两次，尚未定位。

### 支持

| 语法 | 状态 |
|---|---|
| `var` / 赋值 | ✅ |
| 数字、字符串（含 `\n` `\t`）、`+ - * /`、括号 | ✅ |
| 字符串拼接（数字自动转字符串） | ✅ |
| 比较 `> < >= <= == !=` | ✅ |
| `if / else`、`{}` 块 | ✅ |
| `for (init; cond; step) body` | ✅（上限 200 次） |
| `while (cond) body` | ✅（3.11.0 新增） |
| `+=` 累加/拼接 | ✅（3.11.0 新增） |
| `document.write()`（`<br>` 转换行） | ✅ |
| `//` 行注释 | ✅ |

### 不支持

函数、数组、对象、`let/const`、闭包、异常、原型链、
DOM API、事件、定时器、JSON、Promise、正则、ES6+ 语法。

## 2. 桌面与控制台命令

截图 `docs/screenshots/32-x64-commands.png`。

控制台新增 Linux 风格命令：

| 命令 | 作用 |
|---|---|
| `help` | 命令列表 |
| `ls` | 列出 ramdisk 文件与大小 |
| `cat <file>` | 打印文本文件 |
| `ip` | MAC / IP / 网关 / DNS |
| `ping <ip>` | ICMP echo |
| `dns <name>` | 域名解析 |
| `status` | 分辨率、任务、网络栈、应用 |
| `web` | 切到 Web 应用 |
| `run` | 启动 ring3 ELF |
| `clear` / `reboot` | 清屏 / 重启 |
| `<地址>` | 取网页 |
| `<词>` | 搜索 ramdisk 文档 |

## 3. HTTP 现状

| 能力 | 状态 |
|---|---|
| HTTP/1.0 GET、TCP 握手/数据/FIN | ✅ |
| 状态码解析 | ✅ |
| 头/体分离（CRLFCRLF、LFLF、首个 `<`） | ✅ |
| `Content-Length` 截断 / chunked / 301 跟随 / gzip | ⬜ |
| HTTPS/TLS | ⬜ |

## 4. 版本记录

| 版本 | 内容 |
|---|---|
| 3.9.0 | JS 子集解释器、HTTP 状态码 |
| 3.9.1 | if 比较运算符、`<br>` 换行 |
| 3.10.0 | Linux 风格命令（ls/cat/ip/ping/dns/status/web/reboot）、JS for 循环 |
| 3.10.1 | for 循环体边界改为静态扫描（消除重复首行输出） |

## 5. 下一步

1. 修复 for 循环累加执行两次的缺陷
2. chunked + Content-Length + 301 跟随
3. inflate（gzip/deflate/PNG 共用）
4. JS 子集：简单函数与 `while`
