"""Regenerate the catalog docs from firmware and audit the bundled library."""

import argparse
import hashlib
import json
from pathlib import Path
import re


ROOT = Path(__file__).resolve().parents[1]
VENDOR = ROOT / "src" / "IRremoteESP8266"
UPSTREAM = "https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def dump(path, value):
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def catalog():
    text = (ROOT / "profile_catalog.cpp").read_text(encoding="utf-8")
    supported = (VENDOR / "IRac.cpp").read_text(encoding="utf-8").split(
        "bool IRac::isProtocolSupported(", 1
    )[1].split("\n}", 1)[0]
    common_protocols = set(re.findall(r"case decode_type_t::(\w+):", supported))
    rows = re.findall(
        r'\{"([^"]+)", "([^"]+)", "([^"]+)", (\w+), ([\w-]+), ([01]), "([^"]+)"\},',
        text,
    )
    expected = text.split("static const CatalogEntry entries[] = {", 1)[1].split("\n};", 1)[0].count('{"')
    if not rows or len(rows) != expected or len({row[0] for row in rows}) != len(rows):
        raise ValueError("Could not parse all unique catalog rows")
    alias_block = text.split("modelAliases[] = {", 1)[1].split("\n};", 1)[0]
    aliases = {id_: keys.split("|") for id_, keys in re.findall(r'\{"([^"]+)", "([^"]+)"\}', alias_block)}
    if aliases.keys() - {row[0] for row in rows}:
        raise ValueError("A model alias points to an unknown catalog ID")

    entries = []
    for id_, brand, hint, protocol, model, previous, source in rows:
        if not (VENDOR / source).is_file():
            raise ValueError(f"Missing protocol source for {id_}: {source}")
        entries.append(dict(
            id=id_, brand=brand, model_hint=hint, protocol=protocol,
            model_symbol=model, model_aliases=aliases.get(id_, []), previous_power_required=previous == "1",
            common_encoder=protocol in common_protocols,
            source=f"{UPSTREAM}/src/{source}",
            physically_verified_in_multi_ac=False,
        ))
    native_count = sum(row["common_encoder"] for row in entries)
    dump(ROOT / "catalog.json", dict(
        schema=1, library_version="2.9.0", entry_count=len(entries),
        default_build_common_encoder_count=native_count, entries=entries,
    ))
    lines = [
        "# Danh mục cấu hình điều hòa", "",
        f"{len(entries)} mục dựa trên mã nguồn. {native_count} mục có encoder qua API IRac trong cấu hình mặc định để thử khi mất remote. Không mục nào đã được kiểm chứng trên máy thật với bản đa hồ sơ này.", "",
        "Dùng `catalog <hãng/model>` để tìm, rồi `setup start <ô> <id, hãng hoặc model> <tên máy>`. Ví dụ `catalog ARC480A5` tìm một mẫu Daikin đã có trong danh mục. Dùng `brand:daikin` nếu muốn cả hãng, vì `daikin` là ID của một mẫu. Mục chỉ học cần remote; nếu không có encoder chung, hồ sơ phát lại RAW đúng mẫu đã thu. Lệnh `catalog` trên ESP trả `native_supported` theo bản build thực tế.", "",
        "Model trong bảng là gợi ý từ nguồn, không xác định duy nhất từ tên hãng. Ví dụ Funiki RG10B đã được quan sát ở bộ của người dùng, không áp dụng cho mọi Funiki.", "",
        "| ID | Hãng/OEM | Gợi ý mẫu | Giao thức | Mã model có thể nhập | Cách dùng | Nguồn |",
        "|---|---|---|---|---|---|---|",
    ]
    for row, entry in zip(rows, entries):
        id_, brand, hint, protocol, model, _, source = row
        capability = "Học / thử" if entry["common_encoder"] else "Chỉ học"
        models = ", ".join(f"`{key}`" for key in entry["model_aliases"]) or "—"
        lines.append(f"| `{id_}` | {brand} | {hint} | `{protocol}` | {models} | {capability} | [{source}]({entry['source']}) |")
    (ROOT / "CATALOG.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{len(entries)} catalog rows, {native_count} common-encoder candidates")


def vendor_manifest(reference):
    original = {p.relative_to(reference).as_posix(): digest(p) for p in reference.rglob("*") if p.is_file()}
    if not original:
        raise ValueError(f"No original source files in {reference}")
    bundled = {p.relative_to(VENDOR).as_posix(): digest(p) for p in VENDOR.rglob("*") if p.is_file()}
    changed = {name: dict(installed_sha256=sha, bundled_sha256=bundled[name])
               for name, sha in sorted(original.items()) if name in bundled and bundled[name] != sha}
    dump(ROOT / "vendor_manifest.json", dict(
        upstream_version="2.9.0", installed_source=str(reference),
        installed_source_has_prior_esp32_compatibility_patches=True,
        upstream=f"{UPSTREAM}/src", original_file_count=len(original),
        identical_source_files=sum(bundled.get(name) == sha for name, sha in original.items()),
        modified_files=changed, added_files=sorted(bundled.keys() - original.keys()),
        missing_files=sorted(original.keys() - bundled.keys()),
    ))
    print("Bundled library source changes:", ", ".join(changed))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vendor-reference", type=Path)
    args = parser.parse_args()
    catalog()
    if args.vendor_reference:
        vendor_manifest(args.vendor_reference)
