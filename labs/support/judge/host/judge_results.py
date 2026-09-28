"""统一宿主结果：采纳各测试用例的实际执行记录，保留中断前事实，独立保存展示结果。

旧组的 result.json/case.json 只作为过渡输入；宿主日志的 RESULT 文本
不是判定依据。BEGIN 文本仅定位执行阶段，不能制造成功或功能失败。
"""
from __future__ import annotations

from collections import Counter
import json
import os
from pathlib import Path
import re
import sys

SCHEMA_VERSION = 1
STATUSES = ("PASS", "FAIL", "UNIMPLEMENTED", "PREREQUISITE", "CRASH", "TIMEOUT", "INVALID", "NOT_RUN")
PRIORITY = ("INVALID", "CRASH", "TIMEOUT", "FAIL", "PREREQUISITE", "UNIMPLEMENTED", "NOT_RUN")
ANSI = re.compile(r"\x1b\[[0-?]*[ -/]*[@-~]")


def plain(value) -> str:
    """机器字段保持纯文本；终端着色只发生在最终展示层。"""
    return ANSI.sub("", str(value))


def machine_value(value):
    """预期/实际可为数字或结构；只清理其中的ANSI，不改变观测数据类型。"""
    if isinstance(value, str):
        return plain(value)
    if isinstance(value, list):
        return [machine_value(item) for item in value]
    if isinstance(value, dict):
        return {key: machine_value(item) for key, item in value.items()}
    return value


def aggregate_status(statuses) -> str:
    values = list(statuses)
    return next((status for status in PRIORITY if status in values), "PASS")


def atomic_json(path: Path, document) -> None:
    """写完整文档后同目录替换，避免读到半份汇总；逐条记录另用JSONL。"""
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".new")
    temporary.write_text(json.dumps(document, ensure_ascii=False, indent=2) + "\n")
    temporary.replace(path)


def persist_record(path: Path, record: dict) -> None:
    """供新 adapter 使用：每次 oracle 完成后立即持久化一个协议记录。"""
    if record.get("schema_version") != SCHEMA_VERSION or record.get("status") not in STATUSES:
        raise ValueError("测试用例执行记录必须使用schema_version=1及明确的status")
    required = {"lab", "group", "case_id", "name", "variant", "run_id", "phase", "status", "detail", "evidence"}
    if required - record.keys():
        raise ValueError(f"测试用例执行记录缺少字段：{sorted(required - record.keys())}")
    if not isinstance(record["lab"], int) or not 1 <= record["lab"] <= 12:
        raise ValueError("测试用例执行记录lab必须为1–12实验号")
    if not all(isinstance(record[key], str) and record[key] for key in ("group", "case_id", "name", "variant", "run_id", "phase")):
        raise ValueError("测试用例执行记录标识及阶段必须为非空文本")
    record = machine_value({**record, "detail": "" if record["status"] == "PASS" else plain(record["detail"])})
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("a", encoding="utf-8") as stream:
        stream.write(json.dumps(record, ensure_ascii=False) + "\n")
        stream.flush()
        os.fsync(stream.fileno())


def document_entries(document):
    """展开旧的language suite，但绝不把组classification补造为测试用例结果。"""
    if "case_id" in document:
        return [document]
    entries = []
    suite = [document] if "language" in document else document["results"]
    if not isinstance(suite, list):
        raise ValueError("results必须为列表")
    for record in suite:
        if "case_id" in record:
            entries.append(record)
        else:
            for case in record["cases"]:
                entries.append({**case, "variant": record["language"]})
    return entries


def read_entries(path: Path):
    if path.suffix == ".jsonl":
        # 逐行yield，后面的无效/未写完记录不能抹掉此前已经收集的事实。
        content = path.read_text()
        for line in content.splitlines(keepends=True):
            if line.endswith("\n"):
                yield json.loads(line)
        return
    yield from document_entries(json.loads(path.read_text()))


class RecordCollector:
    """收集本次组运行的oracle文档；每个新增最终事实立即追加到宿主journal。

    同一测试用例执行记录经case.json和组result.json重复投影可一致合并。同一文件
    内的重复、不同投影之间的冲突会成为INVALID。迟到的脚本异常不会抹掉
    已完成记录；需要组末清理的adapter必须到清理断言后才发布最终PASS。
    """
    def __init__(self, rows: list[dict], *, run_id="legacy", journal: Path | None = None):
        self.rows = {row["id"]: row for row in rows}
        self.run_id = run_id
        self.journal = journal
        self.records = {}
        self.invalid = {}
        self.source_errors = {}

    def scan(self, paths: list[Path], *, final=False):
        for path in paths:
            try:
                entries = read_entries(path)
                seen = set()
                for entry in entries:
                    if not isinstance(entry, dict):
                        raise ValueError("测试用例执行记录必须为对象")
                    case_id = entry["case_id"]
                    row = self.rows.get(case_id)
                    if row is None:
                        continue
                    variant = entry.get("variant", entry.get("language", ""))
                    if variant == "default":
                        variant = ""
                    phase = entry.get("phase", "main")
                    key = (case_id, variant, phase, entry.get("run_id", self.run_id))
                    if variant not in row["variants"] or phase not in row.get("phases", ["main"]):
                        self.invalid[key] = "记录包含未登记的变体或阶段"
                        continue
                    if key in seen:
                        self.invalid[key] = "同一文档测试用例结果重复"
                    seen.add(key)
                    if entry.get("status") not in STATUSES:
                        self.invalid[key] = "测试用例结果未知或缺失"
                        continue
                    if "schema_version" in entry and entry["schema_version"] != SCHEMA_VERSION:
                        self.invalid[key] = "不支持的结果协议版本"
                        continue
                    if "schema_version" in entry:
                        required = {"lab", "group", "name", "variant", "run_id", "phase", "detail", "evidence"}
                        if required - entry.keys():
                            self.invalid[key] = "统一协议记录字段不完整"
                            continue
                        if entry["lab"] != row.get("lab") or entry["group"] != row.get("group_name"):
                            self.invalid[key] = "统一协议记录与本次实验或组不匹配"
                            continue
                        if not isinstance(entry["run_id"], str) or not entry["run_id"]:
                            self.invalid[key] = "统一协议记录缺少本次启动标识"
                            continue
                    status = entry["status"]
                    detail = "" if status == "PASS" else plain(entry.get("detail", entry.get("reason", entry.get("reason_code", ""))))
                    record = {
                        "schema_version": SCHEMA_VERSION, "lab": row.get("lab", 0),
                        "group": row.get("group_name", "legacy"), "case_id": case_id,
                        "name": row.get("name", row["title"]),
                        "category": row.get("purpose", "functional"),
                        "requirement": row.get("requirement", "required"),
                        "variant": variant or "default", "run_id": entry.get("run_id", self.run_id),
                        "phase": phase, "status": status, "detail": detail,
                        "evidence": plain(entry.get("evidence", str(path))),
                    }
                    for optional in ("step", "expected", "actual"):
                        if optional in entry:
                            record[optional] = machine_value(entry[optional])
                    if key in self.records:
                        previous = self.records[key]
                        if any(previous.get(field) != record.get(field) for field in ("status", "detail", "step", "expected", "actual")):
                            self.invalid[key] = "测试用例结果投影互相冲突"
                    else:
                        self.records[key] = record
                        if self.journal and key not in self.invalid:
                            persist_record(self.journal, record)
                self.source_errors.pop(str(path), None)
            except (OSError, ValueError, KeyError, TypeError) as error:
                if final:
                    self.source_errors[str(path)] = plain(error)

    def finish(self, returncode: int, raw: str = "") -> list[dict]:
        started = set()
        for line in raw.splitlines():
            match = re.fullmatch(r"\[OSLAB JUDGE\] case (.+) BEGIN", line)
            if match:
                name = match[1]
                identity = name.rsplit(" (", 1)[-1].removesuffix(")") if name.endswith(")") else name
                started.add(identity)
        results = []
        for row in self.rows.values():
            records = []
            complete = True
            for variant in row["variants"]:
                for phase in row.get("phases", ["main"]):
                    prefix = (row["id"], variant, phase)
                    keys = list(dict.fromkeys(key for key in (*self.records, *self.invalid) if key[:3] == prefix))
                    if not keys:
                        keys = [(*prefix, self.run_id)]
                    # 同一case/变体/阶段的多次真实启动分别保留；汇总要求所有记录通过。
                    for key in keys:
                        record = self.records.get(key)
                        identity = row["id"] + ("::" + variant if variant else "")
                        invalid = self.invalid.get(key)
                        if not invalid and any(item[0] == row["id"] and (item[1] not in row["variants"] or item[2] not in row.get("phases", ["main"])) for item in self.invalid):
                            invalid = "记录包含未登记的变体或阶段，不能替代必需结果"
                        if record is None or invalid:
                            complete = False
                            if invalid:
                                status, detail = "INVALID", invalid
                            elif started and identity not in started:
                                status, detail = "NOT_RUN", "本次未观察到此测试用例开始，也没有最终oracle记录"
                            else:
                                status = "TIMEOUT" if returncode == 124 else "CRASH" if returncode < 0 else "INVALID"
                                detail = "缺少本次最终oracle记录"
                                if returncode:
                                    detail += f"；组脚本退出 {returncode}"
                                if self.source_errors:
                                    detail += "；无效结果文档：" + "; ".join(self.source_errors.values())
                            record = {
                                "schema_version": SCHEMA_VERSION, "lab": row.get("lab", 0),
                                "group": row.get("group_name", "legacy"), "case_id": row["id"],
                                "name": row.get("name", row["title"]), "category": row.get("purpose", "functional"),
                                "requirement": row.get("requirement", "required"), "variant": variant or "default",
                                "run_id": self.run_id, "phase": phase, "status": status,
                                "detail": detail, "evidence": str(self.journal.parent) if self.journal else "",
                            }
                            if self.journal:
                                persist_record(self.journal, record)
                        records.append(record)
            status = aggregate_status(record["status"] for record in records)
            details = [f"{record['variant']}/{record['phase']}: {record['detail']}" for record in records if record["status"] != "PASS" and record["detail"]]
            variants = {variant: aggregate_status(record["status"] for record in records if record["variant"] == (variant or "default")) for variant in row["variants"]}
            results.append({"case_id": row["id"], "name": row.get("name", row["title"]), "status": status,
                            "detail": "; ".join(details), "reason": "; ".join(details), "variants": variants,
                            "records": records, "complete": complete, "lab": row.get("lab", 0), "category": row.get("purpose", "functional"),
                            "requirement": row.get("requirement", "required"), "group": row.get("group_name", "legacy")})
        return results


def print_summary(results: list[dict], *, color="auto", scope_complete=False, run_complete=True, stream=None):
    stream = stream or sys.stdout
    use_color = color == "always" or color == "auto" and bool(getattr(stream, "isatty", lambda: False)()) and "NO_COLOR" not in os.environ
    counts = Counter(row["status"] for row in results)
    total = len(results)
    passed = bool(results) and counts["PASS"] == total
    print("\n[JUDGE] 本次选择" + ("通过" if passed else "未通过") + f"；计入 {total} 项；" + "，".join(f"{status} {counts[status]}" for status in STATUSES), file=stream)
    if not run_complete:
        print("[JUDGE] 正常运行尚未结束；以下为已经完成的所选测试结果。", file=stream)
    print(f"[JUDGE] 范围：{'所选实验完整登记' if scope_complete else '部分选择'}；最终oracle记录完整 {sum(row.get('complete', row['status'] not in ('NOT_RUN', 'INVALID', 'CRASH', 'TIMEOUT')) for row in results)}/{total}", file=stream)
    categories = Counter((row.get("category", "functional"), row.get("requirement", "required")) for row in results)
    print("[JUDGE] 类别：" + "，".join(f"{ {'functional':'功能','practice':'练习'}[category]}/{ {'required':'必做','optional':'选做','provided':'提供组件'}[requirement]} {count}" for (category, requirement), count in categories.items()), file=stream)
    for row in results:
        status = row["status"]
        if use_color and status in ("PASS", "FAIL"):
            status = ("\x1b[32m" if status == "PASS" else "\x1b[31m") + status + "\x1b[0m"
        print(f"{status:8} LAB{row.get('lab', '?')} {row['case_id']}  {row['name']}", file=stream)
        if row["status"] != "PASS" and row.get("detail", row.get("reason")):
            print("  detail：" + row.get("detail", row.get("reason", "")), file=stream)
    stream.flush()
