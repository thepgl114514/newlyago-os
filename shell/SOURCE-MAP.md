# Shell 源码索引

源码文件：`system/src64/kernel64.c`（总行数 4167）

| 符号 | 行号 | 作用 |
|---|---|---|
| `ui_shell` | 3542 | Shell 主循环（键盘、鼠标、菜单分发） |
| `ui_exec` | 3126 | 命令分发：按前缀匹配执行 |
| `menu_activate` | 3124 | 开始菜单项的动作 |
| `ui_draw` | 2867 | 整个界面重绘（含四个应用） |
| `taskbar_draw` | 2572 | 底部任务栏 |
| `start_menu_draw` | 2570 | 左下开始菜单 |
| `fb_puts_utf8` | 397 | UTF-8 + 中文/ASCII 混合绘制 |
| `tr` | 444 | 英中翻译查表 |
| `ui_fetch` | 2980 | 取网页（DNS + TCP + HTTP + 正文定位） |
| `html_render` | 1230 | HTML → 文本渲染（含 <script> 执行） |
| `js_run` | 1183 | JavaScript 子集解释器入口 |
| `ms_draw` | 2791 | 扫雷绘制 |
| `vfs_open` | 197 | 打开文件（含权限检查） |
| `sys_call` | 3857 | int 0x80 系统调用入口 |
| `sha256` | 1344 | SHA-256 |
| `bn_modexp` | 1693 | 大整数模幂 |

> 行号随代码变动，重新生成可运行 `python tools/gen_source_map.py`（见仓库脚注）。
