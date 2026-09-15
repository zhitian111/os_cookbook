#!/usr/bin/env python3
"""在启动前选择评判范围；所有键盘输入只服务于菜单，不改变guest执行。"""
from __future__ import annotations

from dataclasses import dataclass
import os
from pathlib import Path
import select
import shutil
import sys
import termios
import tty
import unicodedata

# 支持维护工具按文件导入，也支持直接执行本工程入口。
sys.path.insert(0, str(Path(__file__).resolve().parent))
from course_paths_bootstrap import paths


@dataclass(frozen=True)
class Selection:
    labs: tuple[str, ...]
    cases: tuple[str, ...] = ()


@dataclass(frozen=True)
class Row:
    key: tuple
    title: str
    depth: int
    parent: tuple | None
    branch: bool = False


class Menu:
    """只有all/lab/case三层；展开状态与确认范围互不替代。"""
    def __init__(self, experiments, cases):
        self.experiments = experiments
        self.cases = cases
        self.expanded = set()
        self.focus = ('all',)

    def rows(self):
        result = [Row(('all',), 'all — 全部用例', 0, None, True)]
        if ('all',) in self.expanded:
            for lab, title in self.experiments:
                key = ('lab', lab)
                result.append(Row(key, f'实验{lab}：{title}', 1, ('all',), True))
                if key in self.expanded:
                    result.extend(Row(('case', lab, case_id), name, 2, key)
                                  for case_id, name in self.cases[lab])
        result.append(Row(('cancel',), 'cancel — 取消', 0, None))
        return result

    def move(self, key):
        rows = self.rows()
        position = next(i for i, row in enumerate(rows) if row.key == self.focus)
        row = rows[position]
        if key == 'up':
            self.focus = rows[max(0, position - 1)].key
        elif key == 'down':
            self.focus = rows[min(len(rows) - 1, position + 1)].key
        elif key == 'right' and row.branch:
            self.expanded.add(row.key)
        elif key == 'left':
            if row.key in self.expanded:
                self.expanded.remove(row.key)
            elif row.parent is not None:
                self.focus = row.parent

    def selection(self):
        if self.focus == ('cancel',):
            return None
        if self.focus == ('all',):
            return Selection(tuple(str(lab) for lab, _ in self.experiments))
        if self.focus[0] == 'lab':
            return Selection((str(self.focus[1]),))
        return Selection((str(self.focus[1]),), (self.focus[2],))


def load_menu(testcase: Path) -> Menu:
    """实验标题和case各读唯一真源，不维护菜单专用用例列表。"""
    testcase = testcase.resolve()
    paths.add_test_imports(testcase)
    from course_catalog import inventory, load
    cases = {}
    for row in inventory(testcase, set(), set(), tests_root=testcase):
        cases.setdefault(row['lab'], []).append((row['id'], f"{row['name']} ({row['id']})"))
    data = load(tests_root=testcase)
    experiments = sorted((row['id'], row['title'] + ('（选做）' if row.get('optional') else '')) for row in data['experiments'] if row['id'] in cases)
    if not experiments or {lab for lab, _ in experiments} != set(cases):
        raise ValueError('实验登记未完整覆盖公开用例')
    return Menu(experiments, cases)


def _fit(text, width):
    """按终端列数截断中文行，避免长名称折行改变焦点显示。"""
    result, used = [], 0
    for character in text:
        size = 0 if unicodedata.combining(character) else 2 if unicodedata.east_asian_width(character) in 'WF' else 1
        if used + size > width:
            break
        result.append(character)
        used += size
    return ''.join(result)


def _render(menu):
    columns, height = shutil.get_terminal_size((80, 24))
    rows = menu.rows()
    position = next(i for i, row in enumerate(rows) if row.key == menu.focus)
    visible = max(1, height - 5)
    start = max(0, min(position - visible + 1, len(rows) - visible))
    lines = ['选择评判范围；实际调用由内核决定。',
             '↑↓ 移动  → 展开  ← 收起/回父  Enter 确认当前行  Esc/Ctrl-C 取消', '']
    for row in rows[start:start + visible]:
        marker = ('▾' if row.key in menu.expanded else '▸') if row.branch else ' '
        label = _fit(('> ' if row.key == menu.focus else '  ') + '  ' * row.depth + marker + ' ' + row.title, max(1, columns - 1))
        lines.append('\x1b[7m' + label + '\x1b[0m' if row.key == menu.focus else label)
    if len(rows) > visible:
        lines.append(f'可见 {start + 1}–{min(len(rows), start + visible)} / {len(rows)}')
    sys.stdout.write('\x1b[H\x1b[2J' + '\r\n'.join(_fit(line, columns - 1) if '\x1b' not in line else line for line in lines))
    sys.stdout.flush()


def _key(fd):
    byte = os.read(fd, 1)
    if byte in (b'', b'\x03'):
        return 'cancel'
    if byte in (b'\r', b'\n'):
        return 'enter'
    if byte != b'\x1b':
        return ''
    # 独立Esc取消；方向键的CSI/SS3序列完整消费，绝不留给后续串口。
    sequence = byte
    for _ in range(8):
        if not select.select([fd], [], [], .08)[0]:
            return 'cancel'
        sequence += os.read(fd, 1)
        if len(sequence) == 2 and sequence[-1:] not in (b'[', b'O'):
            return 'cancel'
        if len(sequence) > 2 and 0x40 <= sequence[-1] <= 0x7e:
            return {b'A': 'up', b'B': 'down', b'C': 'right', b'D': 'left'}.get(sequence[-1:], '')
    return ''


def choose(testcase: Path) -> Selection | None:
    menu = load_menu(testcase)
    # 自动化和管道缺省全部评判；连一次read也不对非TTY输入执行。
    if not (sys.stdin.isatty() and sys.stdout.isatty()):
        return menu.selection()
    fd = sys.stdin.fileno()
    state = termios.tcgetattr(fd)
    try:
        tty.setraw(fd, termios.TCSANOW)
        sys.stdout.write('\x1b[?1049h\x1b[?25l')
        while True:
            _render(menu)
            key = _key(fd)
            if key == 'cancel':
                return None
            if key == 'enter':
                return menu.selection()
            menu.move(key)
    except KeyboardInterrupt:
        return None
    finally:
        # 丢弃尚未处理的菜单按键，然后恢复原终端；正常启动再接收新的串口输入。
        termios.tcflush(fd, termios.TCIFLUSH)
        termios.tcsetattr(fd, termios.TCSANOW, state)
        sys.stdout.write('\x1b[?25h\x1b[?1049l')
        sys.stdout.flush()
