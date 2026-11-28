# 参与开发

感谢你有兴趣。这个项目欢迎任何形式的贡献：改代码、修文档、报 bug、提想法。

## 先做什么

按优先级：

1. **修 bug** —— 见 [docs/STATUS.md](docs/STATUS.md) 的"已知缺陷"
2. **HTTP 兼容性** —— chunked、Content-Length、301/302
3. **inflate** —— 同时解锁 gzip 与 PNG
4. **JavaScript** —— 数组、字符串方法、`Math`
5. **TLS** —— 密码学底座已完成，缺记录层与握手
6. **中文** —— 扩充 `system/tools/genfont_cn.py` 的字表

## 流程

1. 先开 issue 说明你要做什么（避免和别人的 PR 撞车）
2. Fork → 建分支 → 改 → 本地构建验证
3. 提 PR，描述里写清楚：改了什么、怎么验证的、有什么副作用

## 构建与验证

```powershell
.\build.ps1                 # 并行构建 32 位 + 64 位
qemu-system-x86_64 -drive file=system\build\newlyago-4.4.0-x64.img,format=raw,if=ide `
  -netdev user,id=net0 -device rtl8139,netdev=net0 -m 128 -vga std
```

改了内核就**必须真的启动一次**——这个项目里出现过"编译通过但一进去就三重故障"。

## 代码风格

* C：4 空格缩进，函数体左括号不换行
* 汇编：NASM 语法，注释用 `;`
* 提交信息：`area: what changed`，例如 `net: fix RTL8139 RxSize endianness`

## 不要做的事

* 不要提交构建产物（`build/` 已在 `.gitignore`）
* 不要把别人的代码贴进来却不标来源
* 不要在没有验证的情况下声称"修好了"

## 关于 AI 参与

本项目有 AI 深度参与。如果你发现 AI 写的东西不对，直接在 issue 里指出来，
不用客气——这正是项目需要的。
