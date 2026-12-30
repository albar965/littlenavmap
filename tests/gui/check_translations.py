#!/usr/bin/env python3
"""Checks placeholders like %1 or %dist% in all translation files.

check_translations.py [--update] <folder having *.ts files> ...

A missing or misspelled placeholder results in missing values or in odd texts in the program.
Errors listed in known_translation_errors.txt are shown but do not fail. Use --update to write this file again.
"""
import re
import sys
import xml.etree.ElementTree as ElementTree
from pathlib import Path

KNOWN = Path(__file__).with_name("known_translation_errors.txt")


def placeholders(text: str) -> set:
    # "%L1" is the same as "%1" but uses the number format of the language
    return set(re.findall(r"%\d+|%[a-z]+%", re.sub(r"%L(\d)", r"%\1", text)))


def find_errors(file: Path):
    for context in ElementTree.parse(file).iter("context"):
        for message in context.iter("message"):
            translation = message.find("translation")
            if translation is None or translation.get("type") in ("vanished", "obsolete"):
                continue
            source = message.findtext("source") or ""
            forms = [form.text for form in translation.findall("numerusform")] or [translation.text]
            for text in filter(None, forms):
                different = placeholders(source) ^ placeholders(text)
                if different:
                    start = " ".join(source.split())[:80]
                    yield f"{file.name} | {context.findtext('name')} | {' '.join(sorted(different))} | {start}"


def main() -> int:
    arguments = sys.argv[1:]
    update = "--update" in arguments
    files = [file for folder in arguments if folder != "--update" for file in sorted(Path(folder).glob("*_*.ts"))
             if not file.name.startswith("qt_")]
    errors = sorted({error for file in files for error in find_errors(file)})
    if update:
        KNOWN.write_text("".join(error + "\n" for error in errors), encoding="utf-8", newline="\n")

    known = set(KNOWN.read_text(encoding="utf-8").splitlines()) if KNOWN.exists() else set()
    for error in errors:
        print("KNOWN" if error in known else "ERROR", error)
    new = [error for error in errors if error not in known]
    print(f"{len(files)} files, {len(new)} new and {len(errors) - len(new)} known errors")
    return 1 if new or not files else 0


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
