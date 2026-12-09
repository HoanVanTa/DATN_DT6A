"""Bộ hiểu lệnh tiếng Việt xác định, chạy hoàn toàn offline."""
from dataclasses import dataclass
import re
import unicodedata


HELP = ("Bạn có thể nhập: chỉnh về nhiệt độ 18; giảm xuống 18 độ; tăng 1 độ; "
        "giảm 2 độ; bật điều hòa; tắt điều hòa; quạt vừa; trạng thái. "
        "Mỗi tin nhắn một lệnh. Mức nhiệt dùng được tùy hồ sơ điều hòa.")

# Match the entire request: a number appearing in a question, condition or
# multiple commands is not enough to authorize a device command.
DEVICE = r"(?:\s+(?:dieu hoa|may lanh|may|ac))?"
DEVICE_NAME = r"(?:dieu hoa|may lanh|may|ac)"
UNIT = r"(?:\s*(?:do(?:\s*c)?|c))?"
TARGET_WORDS = r"(?:\s+(?:nhiet do|temperature|temp|che do lam mat|che do cool|muc|nguong|o|ve|len|xuong|den|toi|qua|con|la|bang|thanh|dieu hoa|may lanh|may|ac)){0,6}"
RELATIVE_WORDS = r"(?:\s+(?:nhiet do|nhiet|them|bot|di|dieu hoa|may lanh|may|ac)){0,4}"
_DIGITS = ("khong", "mot", "hai", "ba", "bon", "nam", "sau", "bay", "tam", "chin")
_NUMBER_WORDS = {word: value for value, word in enumerate(_DIGITS)}
_NUMBER_WORDS.update({"muoi": 10, "hai muoi": 20, "ba muoi": 30})
for _base, _prefix in ((10, "muoi"), (20, "hai muoi")):
    _NUMBER_WORDS.update({f"{_prefix} {word}": _base + value for value, word in enumerate(_DIGITS) if value})
_NUMBER_WORDS.update({"hai muoi mot": 21, "hai muoi tu": 24, "hai muoi lam": 25,
                      "muoi tu": 14, "muoi lam": 15})
NUMBER = r"(?:[0-9]{1,2}|" + "|".join(re.escape(word) for word in sorted(_NUMBER_WORDS, key=len, reverse=True)) + ")"


class CommandError(ValueError):
    pass


@dataclass(frozen=True)
class Command:
    action: str
    value: object = None


def normalize(text):
    text = unicodedata.normalize("NFD", text.lower().replace("đ", "d").replace("℃", " do c "))
    text = "".join(c for c in text if unicodedata.category(c) != "Mn")
    return re.sub(r"\s+", " ", text.replace("°", " do ")).strip().rstrip(".!?").strip()


def request_text(text):
    """Remove courtesy words only; keep negations, conditions and questions."""
    for _ in range(4):
        before = text
        text = re.sub(r"^(?:(?:ban )?(?:hay|vui long)|lam on|muon|can|(?:toi|minh|em) (?:muon|can)(?: ban)?|"
                      r"(?:toi|minh|em) (?:bao|yeu cau)(?: ban)?|"
                      r"(?:ban )?(?:giup|cho) (?:toi|minh|em))\s+", "", text)
        text = re.sub(r"^ban oi[, ]+", "", text)
        # A direct address is optional before a command verb. Do not remove
        # "bạn có thể", "bạn có biết", or any question/conditional wording.
        text = re.sub(r"^ban (?=(?:dat|chinh|dieu chinh|cai|dua|chuyen|cho|bat|mo|de|set|ha|giam|tang|tat)\b)", "", text)
        if text == before:
            break
    text = re.sub(r"\s+(?:giup|dum|ho) (?:toi|minh|em)(?=\s|$)", "", text)
    return re.sub(r"(?:\s+(?:nhe|nha|voi|di|a))+$", "", text)


def number(raw):
    return _NUMBER_WORDS[raw] if raw in _NUMBER_WORDS else int(raw)


def parse(text):
    if not isinstance(text, str) or not text.strip() or len(text) > 300:
        raise CommandError("Nhập một lệnh từ 1 đến 300 ký tự.")
    # Preserve the meaning of "nhẹ" before accent folding makes it identical
    # to the courtesy word "nhé".
    text = re.sub(r"\bnhẹ\b", "thấp", unicodedata.normalize("NFC", text), flags=re.IGNORECASE)
    s = request_text(normalize(text))
    if s in ("test", "kiem tra ket noi", "test ket noi"):
        return Command("test")
    if s in ("help", "tro giup", "huong dan", "xin chao", "chao", "ban lam duoc gi"):
        return Command("help")
    if s in ("trang thai", "status", "xem trang thai", "nhiet do hien tai", "dieu hoa the nao",
             "xem nhiet do", "dang bao nhieu do", "may dang o muc nao", "may dang bat hay tat",
             "dieu hoa dang bat hay tat", "dieu hoa dang bao nhieu do", "kiem tra trang thai"):
        return Command("status")
    if s in ("huy hoc", "dung hoc", "cancel"):
        return Command("cancel_learn")
    if s in ("power on", "turn on") or re.fullmatch(r"(?:bat|mo|on)(?: lai)?(?: nguon)?" + DEVICE + r"(?: len| lai)?|" +
                    DEVICE_NAME + r" (?:bat|mo|on)(?: len| lai)?|cho " + DEVICE_NAME + r" (?:bat|mo|on)", s):
        return Command("power", True)
    if s in ("power off", "turn off") or re.fullmatch(r"(?:tat|off)(?: han)?(?: nguon)?" + DEVICE + r"|(?:dung|ngung) " + DEVICE_NAME + r"|" +
                    DEVICE_NAME + r" (?:tat|off)|cho " + DEVICE_NAME + r" (?:tat|off)", s):
        return Command("power", False)
    fan = re.fullmatch(r"(?:(?:dat|chinh|dieu chinh|cho|bat|tang|giam) )?(?:toc do )?quat" + DEVICE +
                       r"(?:\s+(?:o|ve|len|xuong|muc|so|toc do)){0,3} "
                       r"(auto|tu dong|thap|vua|trung binh|cao|manh|nho|yeu|low|medium|high|[123])", s)
    if fan:
        return Command("fan", {"auto": 0, "tu dong": 0, "thap": 1,
                               "nho": 1, "yeu": 1, "low": 1, "1": 1,
                               "vua": 2, "trung binh": 2, "medium": 2, "2": 2,
                               "cao": 3, "manh": 3, "high": 3, "3": 3}[fan[1]])
    if s in ("hoc tat", "hoc lenh tat", "hoc off"):
        return Command("learn", "off")
    match = re.fullmatch(r"hoc(?:\s+(?:nhiet do|lenh))?\s+(" + NUMBER + ")" + UNIT, s)
    if match:
        value = temperature(match[1])
        return Command("learn", f"cool_{value}")

    # "Giảm xuống 18" is an absolute target; "giảm 2 độ" is a delta.
    absolute_patterns = (
        r"(?:dat|chinh|dieu chinh|cai(?: dat)?|dua|chuyen|cho|bat|mo|de|set)" + TARGET_WORDS + r"\s+(" + NUMBER + ")" + UNIT,
        # Device-first requests such as "tôi muốn điều hòa về 22 độ".
        # A direction is required: "điều hòa đang/ở 22 độ" is a statement.
        DEVICE_NAME + r"\s+(?:ve|len|xuong|den|toi|con)" + TARGET_WORDS + r"\s+(" + NUMBER + ")" + UNIT,
        r"(?:ha|giam|tang)" + DEVICE + r"(?:\s+nhiet do)?\s+(?:ve|len|xuong|con|den|toi)" + TARGET_WORDS + r"\s+(" + NUMBER + ")" + UNIT,
        r"(?:nhiet do|muc nhiet do|temperature|temp|xuong|len|ve)" + TARGET_WORDS + r"\s+(" + NUMBER + ")" + UNIT,
        # The stated starting value is context, never a replacement for ESP state.
        r"(?:tu|(?:dang|hien dang)(?: o)?)\s+" + NUMBER + UNIT +
        r"\s*,?\s*(?:(?:gio|bay gio|thi)\s+)?(?:(?:toi|minh|em)\s+)?(?:(?:muon|bao)\s+)?"
        r"(?:(?:chinh|giam|tang|ha|cho)\s+)?(?:xuong|len|ve|con)" + TARGET_WORDS + r"\s+(" + NUMBER + ")" + UNIT,
        r"(" + NUMBER + r")\s*(?:do(?:\s*c)?|c)",
    )
    for pattern in absolute_patterns:
        match = re.fullmatch(pattern, s)
        if match:
            return Command("temperature", temperature(match[1]))
    # ON plus an explicit setpoint is one climate command, not two IR sends.
    combined = re.fullmatch(r"((?:bat|mo)" + DEVICE + r") (?:va|roi) (.+)", s)
    if combined:
        target = parse(combined[2])
        if target.action == "temperature":
            return target
        raise CommandError("Bạn nhập một yêu cầu mỗi lần, ví dụ ‘bật điều hòa ở 28 độ’.")
    match = re.fullmatch(r"(tang|giam|ha)" + RELATIVE_WORDS + r"(?:\s+(" + NUMBER + "))?" + UNIT, s)
    if not match:
        feeling = re.fullmatch(r"(?:cho )?(mat|lanh|am|nong) hon\s+(" + NUMBER + ")" + UNIT, s)
        if feeling:
            return parse(("giam " if feeling[1] in ("mat", "lanh") else "tang ") + str(number(feeling[2])) + " do")
    if match:
        delta = number(match[2]) if match[2] else 1
        if not 1 <= delta <= 5:
            # Common phrasing such as "giảm nhiệt độ 17" names a setpoint.
            # Explicit delta words still mean an amount, never a setpoint.
            if 16 <= delta <= 30 and not re.search(r"\b(?:them|bot|di)\b", s):
                return Command("temperature", delta)
            raise CommandError("Mỗi lần chỉ tăng hoặc giảm từ 1 đến 5°C.")
        return Command("adjust_temperature", delta if match[1] == "tang" else -delta)
    if re.fullmatch(r"(?:(?:bat|tat|chuyen|chinh)(?: sang| ve)? )?(?:che do )?(?:auto|tu dong|manual|manua|thu cong)", s):
        raise CommandError("‘Quạt Auto’ chỉ tự điều chỉnh tốc độ quạt. "
                           "Để dùng tự động theo số người, mở mục Tự động theo số người hoặc nhập ‘bật tự động theo số người’. "
                           "Bạn cũng có thể nhập ‘quạt auto’ hoặc ‘chỉnh về nhiệt độ 22’.")
    if s in ("nong qua", "lanh qua", "mat hon", "am hon", "cho mat hon", "cho am hon"):
        raise CommandError("Bạn muốn đặt bao nhiêu độ hoặc thay đổi mấy độ? "
                           "Ví dụ: ‘giảm xuống 18 độ’ để đặt 18°C; ‘giảm 2 độ’ để giảm 2°C từ mức đang yêu cầu.")
    if re.search(r"\bnhiet do phong\b", s):
        raise CommandError("Web đang hiển thị nhiệt độ cài đặt được yêu cầu, chưa có số đo nhiệt độ phòng. "
                           "Nhập ‘trạng thái’ để xem mức đang yêu cầu.")
    if re.search(r"\bquat\b", s):
        raise CommandError("Bạn muốn quạt thấp, vừa, cao hay Auto? Ví dụ ‘chỉnh quạt về mức vừa’. "
                           "Mức dùng được tùy hồ sơ remote; chưa thể suy ra một mức từ ‘tăng quạt’ hoặc ‘giảm quạt’.")
    raise CommandError("Tôi chưa hiểu câu này. " + HELP)


def temperature(raw):
    value = number(raw)
    if not 16 <= value <= 30:
        raise CommandError("Nhiệt độ phải là số nguyên từ 16 đến 30°C.")
    return value


def describe(command):
    if command.action == "test":
        return "Test nhận lệnh và GPIO trên ESP32"
    if command.action == "power":
        return "Bật điều hòa" if command.value else "Tắt điều hòa"
    if command.action == "temperature":
        return f"Bật / đặt điều hòa {command.value}°C"
    if command.action == "adjust_temperature":
        return f"{'Tăng' if command.value > 0 else 'Giảm'} {abs(command.value)}°C"
    if command.action == "fan":
        return "Đặt quạt " + ("Auto", "thấp", "vừa", "cao")[command.value]
    if command.action == "learn":
        return "Học mã TẮT" if command.value == "off" else f"Học mã COOL {command.value[5:]}°C"
    return {"cancel_learn": "Hủy học remote", "status": "Xem trạng thái", "help": "Trợ giúp"}[command.action]
