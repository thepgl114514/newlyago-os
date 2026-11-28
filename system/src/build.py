# -*- coding: utf-8 -*-
# ============================================================================
# Newlyago OS v1.1.0 - Build system
# 1. Holds ALL user-visible strings in en / fr / de / zh
# 2. Renders every needed CJK glyph to 8x16 half-glyphs (VGA dual font block)
# 3. Emits build/gen.inc, assembles boot.asm + kernel.asm with NASM
# 4. Produces build/newlyago-1.1.0.img (bootable floppy/HD image)
# ============================================================================
import os, sys, subprocess

BASE   = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC    = os.path.join(BASE, "src")
BUILD  = os.path.join(BASE, "build")
VM     = os.path.join(BASE, "vm")
NASM   = os.path.join(BASE, "tools", "nasm-2.16.03", "nasm.exe")
KERNEL_SECTORS = 192

VERSION = "2.2.1"

# ----------------------------------------------------------------------------
# Messages: (ID, en, fr, de, zh)   -- order defines the numeric ids
# ----------------------------------------------------------------------------
M = []
def msg(mid, en, fr, de, zh): M.append((mid, en, fr, de, zh))

msg("PROMPT", "flash> ", "flash> ", "flash> ", "flash> ")
msg("WELCOME1", "Newlyago OS v2.2.1 (x86/x64)", "Newlyago OS v2.2.1 (x86/x64)",
    "Newlyago OS v2.2.1 (x86/x64)", "Newlyago 操作系统 v2.2.1（x86/x64）")
msg("WELCOME2", "FlashShell - type 'help' for commands, 'lang' for language.",
    "FlashShell - tapez 'help' pour les commandes, 'lang' pour la langue.",
    "FlashShell - 'help' für Befehle, 'lang' für Sprache.",
    "FlashShell 命令解释器：输入 help 查看命令，输入 lang 切换语言。")
msg("UNKNOWN", "Unknown command. Type 'help'.", "Commande inconnue. Tapez 'help'.",
    "Unbekannter Befehl. 'help' eingeben.", "未知命令，请输入 help。")
msg("LANG_LIST", "Languages: en, fr, de, zh. Current: ",
    "Langues : en, fr, de, zh. Actuelle : ",
    "Sprachen: en, fr, de, zh. Aktuell: ",
    "可用语言：en, fr, de, zh。当前：")
msg("LANG_SET", "Language set to English.", "Langue définie : français.",
    "Sprache: Deutsch.", "语言已切换为中文。")
msg("USAGE_LANG", "Usage: lang [en|fr|de|zh]", "Usage : lang [en|fr|de|zh]",
    "Aufruf: lang [en|fr|de|zh]", "用法：lang [en|fr|de|zh]")
msg("MEM_A", "Memory: ", "Mémoire : ", "Speicher: ", "内存：")
msg("MEM_KB", " KB (", " Ko (", " KB (", " KB（")
msg("MEM_MB", " MB)", " Mo)", " MB)", " MB）")
msg("CPU_VENDOR", "CPU vendor: ", "Fabricant CPU : ", "CPU-Hersteller: ", "处理器厂商：")
msg("CPU_BRAND", "CPU model: ", "Modèle CPU : ", "CPU-Modell: ", "处理器型号：")
msg("CPU_FAMILY", "Family/Model/Stepping: ", "Famille/Modèle/Pas : ",
    "Familie/Modell/Schritt: ", "系列/型号/步进：")
msg("CPU_FEAT", "Features: ", "Fonctions : ", "Merkmale: ", "特性：")
msg("TIME_LABEL", "Date/time: ", "Date/heure : ", "Datum/Zeit: ", "日期时间：")
msg("UPTIME_A", "Uptime: ", "Durée : ", "Laufzeit: ", "已运行：")
msg("UPTIME_S", " s", " s", " s", " 秒")
msg("INSTALL1", "To install: boot from this media and press 2 in the boot menu.",
    "Installer : démarrez sur ce média et tapez 2 au menu de démarrage.",
    "Installation: Von diesem Medium starten und 2 wählen.",
    "安装方法：从本启动盘启动，在启动菜单按 2。")
msg("INSTALL2", "The installer FORMATS the first hard disk automatically",
    "L'installateur FORMATE automatiquement le premier disque dur",
    "Der Installer FORMATIERT die erste Festplatte automatisch",
    "安装程序会自动格式化第一块硬盘，")
msg("INSTALL3", "and copies Newlyago v2.2.1 onto it.",
    "et copie Newlyago v2.2.1 dessus.",
    "und kopiert Newlyago v2.2.1 darauf.",
    "并将 Newlyago v2.2.1 写入硬盘。")
msg("REBOOTING", "Rebooting...", "Redémarrage...", "Neustart...", "正在重启……")
msg("HALTED", "System halted. Safe to power off.",
    "Système arrêté. Vous pouvez éteindre.",
    "System angehalten. Ausschalten möglich.", "系统已停止，可以安全关机。")
msg("BROWSE_HINT", "Type a link number or page id, b=back, q=quit.",
    "Tapez un numéro ou un id, b=retour, q=quitter.",
    "Nummer oder ID eingeben, b=zurück, q=Ende.",
    "输入链接编号或页面名，b 返回，q 退出。")
msg("NOPAGE", "Page not found.", "Page introuvable.", "Seite nicht gefunden.", "页面不存在。")
msg("FILES_HDR", "Files:", "Fichiers :", "Dateien:", "文件：")
msg("NOFILE", "No such file.", "Fichier introuvable.", "Datei nicht gefunden.", "文件不存在。")
msg("COLOR_OK", "Color set.", "Couleur définie.", "Farbe gesetzt.", "颜色已设置。")
msg("COLOR_USAGE", "Usage: color <fg 0-15> <bg 0-15>", "Usage : color <av 0-15> <ar 0-15>",
    "Aufruf: color <v 0-15> <h 0-15>", "用法：color <前景0-15> <背景0-15>")
msg("VER_LINE", "Newlyago OS version 2.2.1 (x86/x64)", "Newlyago OS version 2.2.1 (x86/x64)",
    "Newlyago OS Version 2.2.1 (x86/x64)", "Newlyago 操作系统 版本 2.2.1（x86/x64）")
msg("HELP_HDR", "Commands - type 'help <cmd>' for details:",
    "Commandes - 'help <cmd>' pour les détails :",
    "Befehle - 'help <Befehl>' für Details:",
    "命令列表——用 help <命令> 查看详情：")
msg("PAGE", "Page: ", "Page : ", "Seite: ", "页面：")
msg("LINKS", "Links:", "Liens :", "Links:", "链接：")
msg("LNK_HOME", "Home", "Accueil", "Startseite", "主页")
msg("LNK_CMDS", "Command list", "Liste des commandes", "Befehlsliste", "命令列表")
msg("LNK_LANGS", "Languages", "Langues", "Sprachen", "语言")
msg("LNK_ABOUT", "About", "A propos", "Über", "关于")
msg("T_HOME", "Newlyago Home", "Accueil Newlyago", "Newlyago-Start", "Newlyago 主页")
msg("HOME_L1", "Welcome to the Newlyago browser.", "Bienvenue dans le navigateur Newlyago.",
    "Willkommen im Newlyago-Browser.", "欢迎使用 Newlyago 简易浏览器。")
msg("HOME_L2", "Pick a link below.", "Choisissez un lien ci-dessous.",
    "Wählen Sie unten einen Link.", "请选择下方链接。")
msg("T_CMDS", "Commands", "Commandes", "Befehle", "命令")
msg("CMDS_L1", "help lang ver about clear echo", "help lang ver about clear echo",
    "help lang ver about clear echo", "help lang ver about clear echo")
msg("CMDS_L2", "mem cpuinfo time uptime ls type", "mem cpuinfo time uptime ls type",
    "mem cpuinfo time uptime ls type", "mem cpuinfo time uptime ls type")
msg("CMDS_L3", "browse color install reboot halt", "browse color install reboot halt",
    "browse color install reboot halt", "browse color install reboot halt")
msg("T_LANGS", "Languages", "Langues", "Sprachen", "语言")
msg("LANGS_L1", "en - English", "en - Anglais", "en - Englisch", "en - 英语")
msg("LANGS_L2", "fr - French", "fr - Français", "fr - Französisch", "fr - 法语")
msg("LANGS_L3", "de - German", "de - Allemand", "de - Deutsch", "de - 德语")
msg("LANGS_L4", "zh - Chinese", "zh - Chinois", "zh - Chinesisch", "zh - 中文")
msg("T_ABOUT", "About Newlyago", "A propos de Newlyago", "Über Newlyago", "关于 Newlyago")
msg("ABOUT_L1", "Newlyago OS v2.2.1 (x86/x64)", "Newlyago OS v2.2.1 (x86/x64)",
    "Newlyago OS v2.2.1 (x86/x64)", "Newlyago OS v1.1.0（x86/x64）")
msg("ABOUT_L2", "A small real operating system.", "Un petit système d'exploitation réel.",
    "Ein kleines echtes Betriebssystem.", "一个小型真实操作系统。")
msg("ABOUT_L3", "(c) 2026 Newlyago Project", "(c) 2026 Newlyago Project",
    "(c) 2026 Newlyago Project", "（c）2026 Newlyago 项目")
msg("FILE_VERSION", "Newlyago 2.2.1 (x86/x64)", "Newlyago 2.2.1 (x86/x64)",
    "Newlyago 2.2.1 (x86/x64)", "Newlyago 1.1.0（x86/x64）")
msg("FILE_LICENSE", "Newlyago License: free to use, study, modify, share.",
    "Licence Newlyago : libre d'utiliser, d'étudier, de modifier, de partager.",
    "Newlyago-Lizenz: frei nutzen, studieren, ändern, teilen.",
    "Newlyago 许可：可自由使用、学习、修改和分享。")
msg("FILE_README",
    "Newlyago 2.2.1\nA real x86/x64 operating system.\nType 'help' for all commands.\nBoot menu: 1=live, 2=install (formats disk).",
    "Newlyago 2.2.1\nUn vrai système x86/x64.\nTapez 'help' pour les commandes.\nMenu: 1=live, 2=installer (formate le disque).",
    "Newlyago 2.2.1\nEin echtes x86/x64-System.\n'help' zeigt alle Befehle.\nMenü: 1=live, 2=installieren (formatiert).",
    "Newlyago 2.2.1\n真实的 x86/x64 操作系统。\n输入 help 查看全部命令。\n启动菜单：1 直接运行，2 安装（自动格式化硬盘）。")

# help text for every command
msg("H_HELP", "help [cmd] - show all commands or explain one command",
    "help [cmd] - affiche toutes les commandes ou explique l'une d'elles",
    "help [Befehl] - zeigt alle Befehle oder erklärt einen",
    "help [命令] - 查看所有命令或解释某个命令")
msg("H_LANG", "lang [en|fr|de|zh] - show or change the display language",
    "lang [en|fr|de|zh] - affiche ou change la langue d'affichage",
    "lang [en|fr|de|zh] - Anzeigesprache anzeigen oder ändern",
    "lang [en|fr|de|zh] - 查看或切换显示语言")
msg("H_VER", "ver - show the system version", "ver - affiche la version du système",
    "ver - zeigt die Systemversion", "ver - 显示系统版本号")
msg("H_ABOUT", "about - information about Newlyago", "about - informations sur Newlyago",
    "about - Informationen über Newlyago", "about - 关于本系统的信息")
msg("H_CLEAR", "clear - clear the screen", "clear - efface l'écran",
    "clear - löscht den Bildschirm", "clear - 清空屏幕")
msg("H_ECHO", "echo <text> - print text to the screen", "echo <texte> - affiche du texte",
    "echo <Text> - gibt Text aus", "echo <文本> - 在屏幕上输出文本")
msg("H_MEM", "mem - show installed memory size", "mem - affiche la taille de la mémoire",
    "mem - zeigt den Speicher an", "mem - 显示内存容量")
msg("H_CPUINFO", "cpuinfo - show CPU vendor, model and features (CPUID)",
    "cpuinfo - affiche fabricant, modèle et fonctions du CPU",
    "cpuinfo - zeigt Hersteller, Modell und Merkmale der CPU",
    "cpuinfo - 显示处理器厂商、型号和特性")
msg("H_TIME", "time - show date and time from the RTC clock",
    "time - affiche la date et l'heure (RTC)",
    "time - zeigt Datum und Uhrzeit (RTC)", "time - 显示日期和时间")
msg("H_UPTIME", "uptime - show how long the system has been running",
    "uptime - affiche la durée de fonctionnement",
    "uptime - zeigt die Systemlaufzeit", "uptime - 显示系统已运行的时间")
msg("H_LS", "ls - list the built-in files", "ls - liste les fichiers intégrés",
    "ls - listet die eingebauten Dateien", "ls - 列出内置文件")
msg("H_TYPE", "type <file> - show the content of a file",
    "type <fichier> - affiche le contenu d'un fichier",
    "type <Datei> - zeigt den Inhalt einer Datei", "type <文件> - 查看文件内容")
msg("H_BROWSE", "browse [page] - simple browser (home, cmds, langs, about)",
    "browse [page] - navigateur simple (home, cmds, langs, about)",
    "browse [Seite] - einfacher Browser (home, cmds, langs, about)",
    "browse [页面] - 简易浏览器")
msg("H_COLOR", "color <fg> <bg> - set text colors, values 0-15",
    "color <av> <ar> - définit les couleurs du texte, 0-15",
    "color <v> <h> - setzt Textfarben, Werte 0-15",
    "color <前景> <背景> - 设置文字颜色，数值 0-15")
msg("H_INSTALL", "install - how to install Newlyago to a hard disk",
    "install - comment installer Newlyago sur un disque dur",
    "install - Installation von Newlyago auf eine Festplatte",
    "install - 查看安装到硬盘的方法")
msg("H_REBOOT", "reboot - restart the computer", "reboot - redémarre l'ordinateur",
    "reboot - startet den Computer neu", "reboot - 重启计算机")
msg("H_HALT", "halt - stop the system safely", "halt - arrête le système proprement",
    "halt - hält das System sicher an", "halt - 安全停止系统")

# ---- 2.2.1: networking, mouse, display mode, system info ----
msg("NET_MAC", "MAC address: ", "Adresse MAC : ", "MAC-Adresse: ", "网卡地址：")
msg("NET_IP", "IP address: ", "Adresse IP : ", "IP-Adresse: ", "IP 地址：")
msg("NET_GW", "Gateway: ", "Passerelle : ", "Gateway: ", "网关：")
msg("NET_DNS", "DNS server: ", "Serveur DNS : ", "DNS-Server: ", "DNS 服务器：")
msg("NET_NIC", "NIC: RTL8139", "Carte: RTL8139", "NIC: RTL8139", "网卡：RTL8139")
msg("NET_DOWN", "No network card found.", "Aucune carte réseau trouvée.",
    "Keine Netzwerkkarte gefunden.", "未找到网卡。")
msg("NET_UP", "Network ready.", "Réseau prêt.", "Netzwerk bereit.", "网络就绪。")
msg("PING_SEND", "PING ", "PING ", "PING ", "测试 ")
msg("PING_FROM", "reply from ", "réponse de ", "Antwort von ", "来自 ")
msg("PING_TIME", " time=", " temps=", " Zeit=", " 耗时=")
msg("PING_MS", " ms", " ms", " ms", " 毫秒")
msg("PING_FAIL", "request timed out", "délai dépassé", "Zeitüberschreitung", "请求超时")
msg("DNS_OK", " resolved to ", " résolu en ", " aufgelöst zu ", " 解析为 ")
msg("DNS_FAIL", "DNS lookup failed", "échec de la résolution DNS",
    "DNS-Auflösung fehlgeschlagen", "域名解析失败")
msg("HTTP_GET", "GET ", "GET ", "GET ", "下载 ")
msg("HTTP_OK", " bytes received", " octets reçus", " Bytes empfangen", " 字节已接收")
msg("HTTP_FAIL", "download failed", "téléchargement échoué",
    "Download fehlgeschlagen", "下载失败")
msg("USAGE_IP", "Usage: ip [addr gw dns]", "Usage : ip [adr gw dns]",
    "Aufruf: ip [adr gw dns]", "用法：ip [地址 网关 DNS]")
msg("USAGE_PING", "Usage: ping <host|IP>", "Usage : ping <hôte|IP>",
    "Aufruf: ping <Host|IP>", "用法：ping <主机或IP>")
msg("USAGE_DNS", "Usage: dns <host>", "Usage : dns <hôte>",
    "Aufruf: dns <Host>", "用法：dns <域名>")
msg("USAGE_WGET", "Usage: wget <host>[/path]", "Usage : wget <hôte>[/chemin]",
    "Aufruf: wget <Host>[/Pfad]", "用法：wget <主机>[/路径]")
msg("MODE_SET", "Display mode: ", "Mode d'affichage : ", "Anzeigemodus: ", "显示模式：")
msg("MOUSE_ON", "Mouse cursor enabled.", "Curseur de souris activé.",
    "Mauszeiger aktiviert.", "鼠标光标已启用。")
msg("MOUSE_OFF", "Mouse cursor disabled.", "Curseur de souris désactivé.",
    "Mauszeiger deaktiviert.", "鼠标光标已关闭。")
msg("SYS_L1", "Newlyago OS 2.2.1  (x86/x64)", "Newlyago OS 2.2.1  (x86/x64)",
    "Newlyago OS 2.2.1  (x86/x64)", "Newlyago OS 2.2.1（x86/x64）")
msg("SYS_L2", "Kernel: 32-bit protected mode, flat GDT",
    "Noyau : mode protégé 32 bits", "Kernel: 32-Bit-Protected-Mode",
    "内核：32 位保护模式")
msg("SYS_L3", "Drivers: VGA, PS/2 kbd, PS/2 mouse, PIT, RTC, CPUID, RTL8139",
    "Pilotes : VGA, clavier, souris, PIT, RTC, CPUID, RTL8139",
    "Treiber: VGA, Tastatur, Maus, PIT, RTC, CPUID, RTL8139",
    "驱动：显卡 键盘 鼠标 时钟 网卡")
msg("SYS_L4", "Network: ARP IPv4 ICMP UDP DNS TCP HTTP",
    "Réseau : ARP IPv4 ICMP UDP DNS TCP HTTP",
    "Netzwerk: ARP IPv4 ICMP UDP DNS TCP HTTP",
    "网络：ARP IPv4 ICMP UDP DNS TCP HTTP")
msg("H_IP", "ip - show or set the network configuration",
    "ip - affiche ou règle la configuration réseau",
    "ip - Netzwerkkonfiguration anzeigen oder setzen",
    "ip - 查看或设置网络配置")
msg("H_PING", "ping <host|IP> - send ICMP echo requests",
    "ping <hôte|IP> - envoie des requêtes ICMP",
    "ping <Host|IP> - sendet ICMP-Echoanfragen",
    "ping <主机或IP> - 发送 ICMP 测试包")
msg("H_DNS", "dns <host> - resolve a name to an IPv4 address",
    "dns <hôte> - résout un nom en adresse IPv4",
    "dns <Host> - löst einen Namen in eine IPv4-Adresse auf",
    "dns <域名> - 把域名解析为 IP 地址")
msg("H_WGET", "wget <host>[/path] - download a page over HTTP",
    "wget <hôte>[/chemin] - télécharge une page en HTTP",
    "wget <Host>[/Pfad] - lädt eine Seite über HTTP",
    "wget <主机>[/路径] - 用 HTTP 下载网页")
msg("H_MOUSE", "mouse [on|off] - show or hide the mouse cursor",
    "mouse [on|off] - affiche ou cache le curseur",
    "mouse [on|off] - Mauszeiger ein/aus",
    "mouse [on|off] - 显示或隐藏鼠标光标")
msg("H_SYSINFO", "sysinfo - summary of the running system",
    "sysinfo - résumé du système", "sysinfo - Systemübersicht",
    "sysinfo - 系统信息总览")

# ----------------------------------------------------------------------------
# CJK font generation: render each needed glyph, split into 8x16 halves,
# deduplicate halves, pack into two VGA font blocks (255 slots each)
# ----------------------------------------------------------------------------
def render_cjk(chars):
    from PIL import Image, ImageDraw, ImageFont
    candidates = [
        r"C:\Windows\Fonts\simsun.ttc",
        r"C:\Windows\Fonts\msyh.ttc",
        r"C:\Windows\Fonts\Deng.ttf",
        r"C:\Windows\Fonts\simhei.ttf",
    ]
    font = None
    for path in candidates:
        if os.path.exists(path):
            try:
                font = ImageFont.truetype(path, 15)
                break
            except Exception:
                continue
    if font is None:
        print("ERROR: no CJK font found"); sys.exit(1)

    halves = {}          # bytes -> slot index
    order  = []          # slot index -> bytes
    charmap = []         # (ucs, lslot, lblk, rslot, rblk)

    # slot layout: block 0 keeps ASCII 32..126; Latin accents 128..175 are
    # restored from the ROM font when a Latin language is active.
    #   block 0: chars 1..31 (31) + 128..255 (128) = 159
    #   block 1: chars 1..255 (255)               = 255   -> 414 total
    def slot_for(idx):
        if idx < 31:
            return (idx + 1, 0)                 # block0, chars 1..31
        if idx < 159:
            return (idx - 31 + 128, 0)          # block0, chars 128..255
        return (idx - 159 + 1, 1)               # block1, chars 1..255

    def half_slot(data):
        if data in halves:
            return halves[data]
        idx = len(order)
        if idx >= 414:
            print("ERROR: too many CJK halves (%d)" % idx); sys.exit(1)
        halves[data] = idx
        order.append(data)
        return idx

    for ch in sorted(chars):
        # render on a slightly larger canvas, then crop the 16x16 cell so that
        # no part of the glyph is clipped by the VGA character cell
        img = Image.new("1", (18, 18), 0)
        d = ImageDraw.Draw(img)
        d.text((1, 1), ch, font=font, fill=1)
        img = img.crop((1, 1, 17, 17))
        px = img.load()
        # split into left / right 8-pixel halves
        left = bytearray(); right = bytearray()
        for y in range(16):
            lb = 0; rb = 0
            for x in range(8):
                if px[x, y]:   lb |= 0x80 >> x
                if px[x+8, y]: rb |= 0x80 >> x
            left.append(lb); right.append(rb)
        li, lk = slot_for(half_slot(bytes(left)))
        ri, rk = slot_for(half_slot(bytes(right)))
        charmap.append((ord(ch), li, lk, ri, rk))

    # split into the three BIOS-load chunks
    b0a = order[:31]
    b0b = order[31:159]
    b1  = order[159:]
    return charmap, b0a, b0b, b1

def main():
    os.makedirs(BUILD, exist_ok=True)
    os.makedirs(VM, exist_ok=True)

    # ---- collect CJK characters ----
    chars = set()
    for (_, en, fr, de, zh) in M:
        for ch in zh:
            if ord(ch) >= 0x80:
                chars.add(ch)
    print("CJK chars needed: %d" % len(chars))
    charmap, b0a, b0b, b1 = render_cjk(chars)
    print("VGA half-glyphs: block0a=%d block0b=%d block1=%d" % (len(b0a), len(b0b), len(b1)))

    # ---- emit gen.inc ----
    out = []
    out.append("; auto-generated by build.py - do not edit\n")
    for i, (mid, en, fr, de, zh) in enumerate(M):
        out.append("MSG_%s equ %d" % (mid, i))
    out.append("")
    for i, (mid, en, fr, de, zh) in enumerate(M):
        for lang, s in (("en", en), ("fr", fr), ("de", de)):
            raw = s.encode("cp437", errors="replace")
            out.append("str_%d_%s: db %s,0" % (i, lang, ",".join(str(b) for b in raw)))
        raw = zh.encode("utf-16-le")
        words = [str(raw[j] | (raw[j+1] << 8)) for j in range(0, len(raw), 2)]
        out.append("str_%d_zh: dw %s,0" % (i, ",".join(words) if words else "0"))
    out.append("align 4")
    out.append("msg_table:")
    for i in range(len(M)):
        out.append("    dd str_%d_en, str_%d_fr, str_%d_de, str_%d_zh" % (i, i, i, i))
    out.append("")
    # fonts
    def emit_font(name, blocks):
        out.append("%s:" % name)
        for h in blocks:
            out.append("    db " + ",".join(str(b) for b in h))
        if not blocks:
            out.append("    db 0")
    emit_font("zh_font_b0a", b0a)
    emit_font("zh_font_b0b", b0b)
    emit_font("zh_font_b1", b1)
    out.append("ZH_FONT_B0A_COUNT equ %d" % len(b0a))
    out.append("ZH_FONT_B0B_COUNT equ %d" % len(b0b))
    out.append("ZH_FONT_B1_COUNT equ %d" % len(b1))
    # glyph map: dw ucs, db lslot, lblk, rslot, rblk ; terminator
    out.append("zh_map:")
    for (ucs, ls, lb, rs, rb) in charmap:
        out.append("    dw %d" % ucs)
        out.append("    db %d,%d,%d,%d" % (ls, lb, rs, rb))
    out.append("    dw 0")
    with open(os.path.join(BUILD, "gen.inc"), "w", encoding="ascii") as f:
        f.write("\n".join(out) + "\n")

    # ---- assemble ----
    for src, dst in (("boot.asm", "boot.bin"), ("kernel.asm", "kernel.bin"),
                     ("install.asm", "install.bin")):
        r = subprocess.run([NASM, "-f", "bin", "-I", SRC + os.sep, "-I", BUILD + os.sep,
                            os.path.join(SRC, src), "-o", os.path.join(BUILD, dst)],
                           capture_output=True, text=True)
        if r.returncode != 0:
            print(r.stdout); print(r.stderr); sys.exit(1)

    with open(os.path.join(BUILD, "boot.bin"), "rb") as f:
        boot = f.read()
    with open(os.path.join(BUILD, "kernel.bin"), "rb") as f:
        kern = f.read()
    with open(os.path.join(BUILD, "install.bin"), "rb") as f:
        inst = f.read()
    assert len(boot) == 512, "boot sector must be 512 bytes"
    if len(kern) > KERNEL_SECTORS * 512:
        print("ERROR: kernel too big: %d bytes" % len(kern)); sys.exit(1)
    if len(inst) > 4 * 512:
        print("ERROR: installer too big: %d bytes" % len(inst)); sys.exit(1)
    kern = kern.ljust(KERNEL_SECTORS * 512, b"\0")
    inst = inst.ljust(4 * 512, b"\0")

    img = (boot + kern + inst).ljust(1474560, b"\0")   # 1.44 MB image
    imgpath = os.path.join(BUILD, "newlyago-%s.img" % VERSION)
    with open(imgpath, "wb") as f:
        f.write(img)
    print("image: %s (%d bytes)" % (imgpath, len(img)))

    # blank 32 MiB hard disk for the VM install test
    hdd = os.path.join(VM, "newlyago-hdd.img")
    if not os.path.exists(hdd):
        with open(hdd, "wb") as f:
            f.truncate(32 * 1024 * 1024)
        print("blank VM hard disk: %s" % hdd)

if __name__ == "__main__":
    main()
