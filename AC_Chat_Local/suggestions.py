"""Local command proposals. Proposals never execute a command."""
from difflib import SequenceMatcher
import re

from commands import NUMBER, number, normalize, request_text


def propose(text):
    if not isinstance(text, str) or not 0 < len(text) <= 300:
        return []
    s = request_text(normalize(text))
    # Keep negations, conditions, timers and multi-command requests out of
    # control proposals. Never turn a denied request into a positive command.
    if re.search(r"\b(?:khong|dung|ko|neu|khi|roi|va|hay|sau|phut)\b", s):
        return []
    values = [number(m[0]) for m in re.finditer(r"(?<!\w)" + NUMBER + r"(?!\w)", s)]
    if len(values) > 1 or re.search(r"-\s*[0-9]|[0-9][.,][0-9]", s):
        return []
    words = set(s.split())

    def has(*vocabulary):
        return any(w == v or min(len(w), len(v)) >= 4 and SequenceMatcher(None, w, v).ratio() >= .8
                   for w in words for v in vocabulary)

    if "phong" in words and has("nhiet"):
        return [("Nhiệt độ cài đặt / trạng thái", "Trạng thái")]
    if has("quat", "gio") or s == "auto":
        if has("auto", "dong"):
            return [("Quạt Auto", "Quạt tự động")]
        if has("thap", "nho", "low"):
            return [("Quạt thấp", "Quạt thấp")]
        if has("cao", "manh", "high"):
            return [("Quạt cao", "Quạt cao")]
        if has("vua", "trung", "medium"):
            return [("Quạt vừa", "Quạt vừa")]
        return [("Quạt Auto", "Quạt tự động"), ("Quạt thấp", "Quạt thấp"), ("Quạt vừa", "Quạt vừa")]
    if values:
        value = values[0]
        if 16 <= value <= 30 and (has("nhiet", "chinh", "giam", "tang", "dat", "mo", "bat", "temp") or s.isdigit()):
            return [(f"Đặt {value}°C · bật làm mát", f"Đặt {value} độ")]
        return []
    if has("nong", "mat", "giam", "lanh", "am", "tang", "nhiet"):
        if has("nong", "mat", "giam"):
            return [("Giảm 1°C", "Giảm 1 độ"), ("Giảm 2°C", "Giảm 2 độ")]
        if has("lanh", "am", "tang"):
            return [("Tăng 1°C", "Tăng 1 độ"), ("Tăng 2°C", "Tăng 2 độ")]
        return [("Đặt 26°C · bật làm mát", "Đặt 26 độ"), ("Xem trạng thái", "Trạng thái")]
    vocabulary = ["Bật điều hòa", "Tắt điều hòa", "Trạng thái", "Quạt tự động", "Quạt thấp", "Quạt vừa", "Quạt cao"]
    ranked = sorted(((SequenceMatcher(None, s, normalize(command)).ratio(), command) for command in vocabulary), reverse=True)
    return [(command, command) for score, command in ranked[:2] if score >= .84]
