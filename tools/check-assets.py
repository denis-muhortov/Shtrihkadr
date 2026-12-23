#!/usr/bin/env python3
"""Покрытие графики: каждая из 87 пиктограмм, 9 логотипов и 10 значков трея должна использоваться.

python tools/check-assets.py            проверить, код выхода 1 при расхождениях
python tools/check-assets.py --write    обновить карту docs/ICONS.md
"""
import re
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
APP = ROOT / "src" / "app"
MAP = ROOT / "docs" / "ICONS.md"
STATES = ["ready", "recording", "paused", "saving", "attention"]
STATE_TITLES = ["Готово", "Запись", "Пауза", "Сохранение", "Требует внимания"]


def read(path: Path) -> str:
    return path.read_text(encoding="utf-8-sig")


def catalog() -> list[tuple[str, str]]:
    """Строки «| Название | [файл](ui/файл.svg) |» справочника assets/README.md."""
    return [(name, title.strip()) for title, name in
            re.findall(r"^\| ([^|]+) \| \[[^\]]+\]\(ui/([\w-]+)\.svg\)", read(ROOT / "assets/README.md"), re.M)]


def code_icons() -> dict[str, tuple[str, str]]:
    """Таблица kIcons: файл → (имя перечисления, русское название)."""
    table = read(ROOT / "src/core/ui/icons.h")
    return {file: (enum, title) for enum, file, title in
            re.findall(r'\{Icon::(\w+), IconGroup::\w+, "([\w-]+)", L"([^"]+)"\}', table)}


def strip_comments(text: str) -> str:
    return re.sub(r"//[^\n]*|/\*.*?\*/|<!--.*?-->", "", text, flags=re.S)


def usages(icons: dict[str, tuple[str, str]]) -> dict[str, set[str]]:
    by_enum = {enum: file for file, (enum, _) in icons.items()}
    found: dict[str, set[str]] = defaultdict(set)
    for path in sorted(APP.rglob("*")):
        if path.suffix not in {".cpp", ".h", ".xaml"} or "Generated Files" in path.parts:
            continue
        text, name = strip_comments(read(path)), path.relative_to(APP).as_posix()
        for enum in re.findall(r"\bIcon::(\w+)", text):
            if enum in by_enum:
                found[by_enum[enum]].add(name)
        for glyph in re.findall(r'(?:Glyph="|Glyph\(L")([\w-]+)"', text):
            found[glyph].add(name)
    return found


def brand_usages() -> dict[str, set[str]]:
    found: dict[str, set[str]] = {p.stem: set() for p in sorted((ROOT / "assets/brand").glob("*.svg"))}
    places = [p for p in APP.rglob("*") if p.suffix in {".cpp", ".h", ".xaml"} and "Generated Files" not in p.parts]
    places += [ROOT / "README.md", ROOT / "installer/README.md"]
    for path in places:
        if not path.exists():
            continue
        text = strip_comments(read(path)) if path.suffix != ".md" else read(path)
        for stem in found:
            if re.search(rf'(?<![\w-]){re.escape(stem)}(?:\.svg|")', text):
                found[stem].add(path.relative_to(ROOT).as_posix())
    return found


def main() -> int:
    problems: list[str] = []
    listed, icons = catalog(), code_icons()
    files = {p.stem for p in (ROOT / "assets/ui").glob("*.svg")}
    names = {name for name, _ in listed}
    for kind, left, right in (("нет в справочнике", files, names), ("нет файла", names, files),
                              ("нет в icons.h", files, set(icons)), ("лишний в icons.h", set(icons), files)):
        problems += [f"{kind}: {name}" for name in sorted(left - right)]
    for name, title in listed:
        if name in icons and icons[name][1] != title:
            problems.append(f"название не совпадает: {name} — «{title}» в справочнике, «{icons[name][1]}» в icons.h")

    used = usages(icons)
    problems += [f"нет такого значка: {name} ({', '.join(sorted(places))})" for name, places in used.items() if name not in files]
    problems += [f"не используется: {name}" for name in sorted(files) if not used.get(name)]

    brand = brand_usages()
    problems += [f"логотип без применения: {name}" for name, places in brand.items() if not places]
    resources = read(APP / "resources.rc").replace("\\\\", "/")
    problems += [f"нет в resources.rc: tray/{theme}/{state}.ico" for theme in ("light", "dark") for state in STATES
                 if f"assets/windows/tray/{theme}/{state}.ico" not in resources]

    if "--write" in sys.argv:
        lines = ["# Карта использования графики", "",
                 "Файл создаёт `python tools/check-assets.py --write`, та же программа проверяет полноту в CI.", "",
                 "## Пиктограммы", "", "| Команда | SVG | Где используется |", "| --- | --- | --- |"]
        lines += [f"| {title} | [{name}](../assets/ui/{name}.svg) | "
                  f"{', '.join(f'`{p}`' for p in sorted(used.get(name, ()))) or '—'} |" for name, title in listed]
        lines += ["", "## Логотипы", "", "| Файл | Где используется |", "| --- | --- |"]
        lines += [f"| [{name}](../assets/brand/{name}.svg) | {', '.join(f'`{p}`' for p in sorted(places)) or '—'} |"
                  for name, places in brand.items()]
        lines += ["", "## Область уведомлений", "", "Вариант выбирает `shell/tray.cpp` по фону панели задач Windows.", "",
                  "| Состояние | Светлая панель | Тёмная панель |", "| --- | --- | --- |"]
        lines += [f"| {title} | [ICO](../assets/windows/tray/light/{state}.ico) | [ICO](../assets/windows/tray/dark/{state}.ico) |"
                  for state, title in zip(STATES, STATE_TITLES)]
        MAP.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")

    print(f"Пиктограмм: {len(files)}, используется: {sum(1 for f in files if used.get(f))}; "
          f"логотипов: {len(brand)}, используется: {sum(1 for p in brand.values() if p)}; значков трея: {len(STATES) * 2}")
    for problem in problems:
        print("  " + problem)
    return 1 if problems else 0


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
