"""Interpret short answers against the question currently shown by the ESP32."""
import re
from commands import normalize


USER_GUIDE = (
    "Bạn có thể thực hiện các bước ngay trong cuộc chat.\n\n"
    "1. Mở Kết nối thiết bị, nhập địa chỉ ESP32 và khóa API.\n"
    "2. Chưa có hồ sơ thì bấm Tạo hồ sơ, chọn ô lưu và hãng, rồi đặt tên máy. Model có thể bỏ qua. Đã có hồ sơ thì bấm Bắt đầu điều khiển.\n"
    "3. Chọn Có nếu còn remote dùng được để học từng bước. Chọn Không để thử từng bộ mã có sẵn của hãng và xác nhận kết quả. Nếu chưa có bộ mã phù hợp, cần tìm thêm thông tin máy hoặc học từ remote tương thích.\n"
    "4. Khi học, bấm remote đúng hướng dẫn rồi chọn Đã bấm nút. Mình sẽ kiểm tra kết quả từ ESP32 trước khi hướng dẫn bước tiếp theo.\n"
    "5. Chọn hồ sơ rồi nhập bật điều hòa, tắt điều hòa, chỉnh về nhiệt độ 18, giảm xuống 18 độ, giảm 2 độ hoặc quạt vừa. "
    "‘Giảm xuống 18 độ’ đặt thẳng mức 18°C; ‘giảm 2 độ’ giảm 2°C từ mức đang yêu cầu trên web. "
    "Lệnh đặt nhiệt độ yêu cầu BẬT làm mát. Mức nhiệt dùng được tùy hồ sơ; mẫu RAW chỉ phát lại tổ hợp đã học.\n\n"
    "Bạn có thể hỏi ‘hiện có bao nhiêu người’, ‘cảm biến đang hoạt động không’ hoặc ‘quy tắc tự động theo số người’. "
    "Mục Tự động theo số người cho sửa ngưỡng và chủ động bật sau khi thiết lập đếm qua cửa. "
    "Lệnh điều khiển thủ công sẽ tắt tự động để giữ lựa chọn của bạn. Quạt Auto chỉ tự điều chỉnh tốc độ quạt.\n\n"
    "Khi thử mã, quan sát điều hòa rồi chọn kết quả. Bạn có thể bấm nút hoặc gõ câu trả lời ngắn."
)

YES = {"co", "co a", "co nhe", "co chu", "dung", "dung roi", "vang", "uh", "ua", "ok"}
NO = {"khong", "khong a", "khong nhe", "khong co", "chua", "chua a"}
READY = {"san sang", "da san sang", "xong", "da xong", "roi", "tiep tuc", "da chuan bi", "da chuan bi xong"}
CANCEL = {"huy", "huy hoc", "dung hoc", "huy thiet lap", "dung thiet lap", "cancel"}
PROFILE = {"tao ho so", "khoi tao ho so", "them ho so", "them may", "them dieu hoa", "chon ho so", "chon may"}
HELP = {"help", "tro giup", "huong dan", "huong dan su dung", "cach su dung", "dung the nao"}
CONFIG_HELP = {"huong dan cau hinh", "cach cau hinh", "cau hinh thiet bi", "huong dan thiet lap"}
CONTROL = {"bat dau dieu khien", "dieu khien may", "dung ho so da luu"}

LEARNING_STEPS = {
    "on": ("temp_up_1", "lệnh bật"),
    "temp_up_1": ("temp_up_2", "lần tăng nhiệt độ thứ nhất"),
    "temp_up_2": ("temp_down_1", "lần tăng nhiệt độ thứ hai"),
    "temp_down_1": ("temp_down_2", "lần giảm nhiệt độ thứ nhất"),
    "temp_down_2": ("fan_choice", "lần giảm nhiệt độ thứ hai"),
    "fan_low": ("fan_medium", "mức quạt thấp"),
    "fan_medium": ("fan_high", "mức quạt vừa"),
    "fan_high": ("fan_auto", "mức quạt cao"),
    "fan_auto": ("off", "mức quạt AUTO"),
    "off": (None, "lệnh tắt"),
}

TEMPERATURE_STEPS = {"temp_up_1": 1, "temp_up_2": 1, "temp_down_1": -1, "temp_down_2": -1}


def temperature_step(status):
    event = status.get("event") or {}
    phase = status.get("phase")
    recovering = phase in {"learn_retry", "learn_reposition"} or (
        phase == "learn_raw" and status.get("learning_reposition_supported") is True)
    step = event.get("step") if recovering else phase
    if step not in TEMPERATURE_STEPS:
        return None
    target = event.get("expected_temperature")
    if type(target) not in (int, float) or not 17 <= target <= 30:
        match = re.search(r"(\d+(?:\.\d+)?)\s*°C", event.get("message", ""))
        target = float(match[1]) if match else None
    if target is None or not 17 <= target <= 30 or int(target) != target:
        return {"step": step, "target": None, "before": None,
                "retry": "Chọn Tiếp tục học để đọc lại mức cần thu rồi mới thao tác remote; chưa tăng hoặc giảm thêm lúc này."}
    target = int(target)
    direction = TEMPERATURE_STEPS[step]
    before = target - direction
    button = "tăng" if direction == 1 else "giảm"
    recovery = "giảm" if direction == 1 else "tăng"
    destination = "lên" if direction == 1 else "xuống"
    if status.get("learning_reposition_supported") is True:
        retry = (f"Nếu remote đã ở {target}°C, chọn “Chuẩn bị thu lại” để tạm dừng. "
                 f"Đưa remote về {before}°C rồi chọn “Bắt đầu thu lại”.")
    else:
        retry = (f"Nếu remote đã ở {target}°C nhưng mẫu chưa được nhận: che đầu phát hoặc hướng ra khỏi KY-022, "
                 f"bấm {recovery} về {before}°C để chuẩn bị. Sau đó hướng lại mắt thu và bấm {button} "
                 f"đúng một lần tới {target}°C. Không bấm {button} tiếp từ {target}°C.")
    return {"step": step, "target": target, "before": before,
            "action": f"Từ {before}°C, bấm {button} đúng một lần {destination} {target}°C.",
            "retry": retry}


def retry_instruction(status):
    step = temperature_step(status)
    power = power_step(status)
    return step["retry"] if step else power["retry"] if power else ""


def power_step(status):
    event = status.get("event") or {}
    step = event.get("step") if status.get("phase") == "learn_retry" else status.get("phase")
    if step not in {"on", "off"}:
        return None
    if step == "off":
        return {"target": "off", "before": "on",
                "action": "Kiểm tra remote đang BẬT, rồi bấm nút tắt OFF riêng hoặc POWER đúng một lần để TẮT trên remote.",
                "retry": ("Nếu remote đã TẮT nhưng mẫu chưa được nhận: che đầu phát hoặc hướng khỏi KY-022, "
                          "bấm nút bật làm mát (COOL nếu có nút riêng, hoặc POWER/ON) để BẬT lại. Nếu web đang tạm dừng, chọn Tiếp tục học. "
                          "Khi bot đang chờ OFF, hướng lại mắt thu và bấm OFF/POWER đúng một lần để TẮT. "
                          "Không dùng ON/OFF trong phần TIMER.")}
    return {"target": "on", "before": "off",
            "action": "Kiểm tra remote đang TẮT, rồi bấm nút bật làm mát: COOL nếu có nút riêng, hoặc POWER/ON.",
            "retry": ("Nếu remote đã BẬT nhưng mẫu chưa được nhận: che đầu phát hoặc hướng khỏi KY-022, "
                      "bấm OFF riêng hoặc POWER để TẮT lại. Nếu web đang tạm dừng, chọn Tiếp tục học. "
                      "Khi bot đang chờ ON, hướng lại mắt thu và bấm nút bật làm mát một lần để BẬT. Không dùng nút TIMER.")}


def is_press_confirmation(text):
    answer = normalize(text)
    if answer.startswith("toi "):
        answer = answer[4:]
    return answer in {"da bam", "da bam nut", "bam roi", "da bam roi", "xong", "da xong"}


def rejection_reason(status):
    event = status.get("event") or {}
    match = re.search(r"(?:mẫu:\s*|reason[=:]\s*)([a-z_]+)", event.get("message", ""))
    return match[1] if event.get("code") == "LEARN_REJECTED" and match else ""


def rejection_help(status):
    event = status.get("event") or {}
    step = event.get("step") or status.get("phase")
    reason = rejection_reason(status)
    if reason == "invalid_frame":
        return ("Đã nhận phần đầu khung Daikin nhưng dữ liệu hoặc checksum chưa hợp lệ, nên chưa lưu mẫu. "
                "Giữ nguyên trạng thái cần học, hướng remote vào mắt thu cách 0,5–1 m và bấm lại đúng bước. "
                "Nếu đã đổi nhiệt độ hoặc bật/tắt, xem hướng dẫn thu lại để đưa remote về trạng thái trước khi bấm.")
    if reason == "incomplete_frame":
        return ("Đã thấy phần đầu khung Daikin nhưng chưa thu đủ dữ liệu, nên chưa nhận làm mẫu RAW. "
                "Hướng remote thẳng vào mắt thu cách 0,5–1 m rồi thử lại đúng bước. "
                "ARC480A36 dùng COOL để bật làm mát và OFF riêng để tắt; ON/OFF ở phần TIMER là hẹn giờ.")
    if status.get("phase") == "learn_retry" or reason == "not_ready":
        return ("Lượt học đang tạm dừng nên các lần bấm remote lúc này chưa được ghi lại. "
                "Bạn chọn Tiếp tục học trên web trước, chờ hiện bước đang học rồi mới bấm remote.")
    if reason == "bad_envelope":
        capture = status.get("capture") or {}
        details = {
            "raw_count": "Chuỗi thu chưa đủ độ dài của một mẫu hoàn chỉnh. ",
            "zero_interval": "Chuỗi thu có khoảng xung không hợp lệ. ",
            "long_mark": "Chuỗi thu có xung kéo dài bất thường. ",
            "duration": "Thời lượng khung thu nằm ngoài điều kiện kiểm tra. ",
            "short_pulses": "Chuỗi thu có quá nhiều xung rất ngắn. ",
        }
        detail = details.get(capture.get("envelope_issue"), "") if (
            capture.get("reason") == reason and capture.get("step") == step
        ) else ""
        return ("Đầu thu có nhận dữ liệu nhưng chuỗi xung chưa đạt điều kiện để lưu thành mẫu. " + detail +
                "Bạn hướng remote thẳng vào KY-022, thử cách khoảng 0,5–1 m và bấm ngắn một lần. "
                "Nếu vẫn lặp lại, cần kiểm tra chi tiết dữ liệu thu và đầu thu; chưa thể kết luận do bạn bấm hai lần.")
    if reason == "overflow":
        return "Dữ liệu thu bị tràn. Bạn nhả hẳn nút remote, chờ một chút rồi bấm ngắn một lần ở đúng bước."
    if reason == "wrong_power":
        return ("Đã thu tín hiệu nhưng trạng thái nguồn chưa đúng. " + (
            "Bước này cần TẮT: kiểm tra remote đang bật rồi bấm POWER một lần để tắt." if step == "off" else
            "Bước này cần BẬT. Nếu vừa bấm POWER hai lần, remote có thể đã bật rồi tắt lại. "
            "Bạn kiểm tra màn hình remote và làm đúng trạng thái bot đang yêu cầu."))
    if reason == "wrong_temperature":
        return "Đã nhận tín hiệu nhưng nhiệt độ chưa đúng bước. Bạn xem đúng số độ bot yêu cầu, giữ COOL và mức quạt đang được hướng dẫn."
    if reason == "wrong_fan":
        actual = capture_observation(status)
        expected = fan_label(status.get("learning_expected_fan"), "mức đang được hướng dẫn")
        return (actual + "\n" if actual else "Đã nhận tín hiệu. ") + f"Bước này cần giữ quạt {expected}. Bạn giữ nguyên nhiệt độ và chọn lại đúng mức quạt nhé."
    if reason == "select_cool_celsius":
        return "Đã nhận tín hiệu nhưng chưa ở COOL và đơn vị °C. Bạn chọn hình bông tuyết và °C trên remote rồi thử đúng bước."
    if reason in {"wrong_protocol", "wrong_model"}:
        return "Tín hiệu nhận được chưa khớp mẫu/model đã chọn. Bạn kiểm tra remote đúng máy; nếu chưa chắc model, có thể tạo lại hồ sơ theo hãng."
    if reason == "unknown_state":
        if step in {"on", "off"}:
            target = "TẮT" if step == "off" else "BẬT"
            return f"Có xung đến nhưng chưa giải mã được trạng thái {target} của remote. Chưa thể xác nhận mẫu chỉ từ lần bấm POWER."
        return "Có dữ liệu đến nhưng chưa đọc được trạng thái phù hợp. Bạn dùng đúng nút của bước đang học, không bấm chức năng phụ hoặc giữ nút."
    return "Có tín hiệu đến mắt thu, nhưng chưa khớp bước này. Bạn kiểm tra đúng nút, nhiệt độ và mức quạt rồi thử lại nhé."


def check_remote_press(expected, status):
    """Check the ESP's actual step without accepting or advancing a capture."""
    if (not isinstance(expected, dict) or not isinstance(expected.get("phase"), str) or
            expected["phase"] not in LEARNING_STEPS):
        raise ValueError("Bạn mở bước học đang chờ rồi chọn Đã bấm nút nhé.")
    if (type(expected.get("sequence")) is not int or not 0 <= expected["sequence"] <= 0xFFFFFFFF or
            not isinstance(expected.get("boot_id"), str) or not expected["boot_id"]):
        raise ValueError("Thiếu thông tin bước học cần kiểm tra.")
    if "capture_sequence" in expected and (type(expected["capture_sequence"]) is not int or
            not 0 <= expected["capture_sequence"] <= 0xFFFFFFFF):
        raise ValueError("Mốc dữ liệu thu không hợp lệ.")
    step = expected["phase"]
    next_step, label = LEARNING_STEPS[step]
    phase = status.get("phase")
    event = status.get("event") or {}
    advanced = (type(event.get("sequence")) is int and
                0 < (event["sequence"] - expected["sequence"]) % (1 << 32) < (1 << 31))
    outcome, received, continue_ui = "waiting", False, False
    message = f"Mình chưa nhận được tín hiệu phù hợp cho {label}. Bạn hướng remote vào mắt thu, bấm lại một lần rồi chọn Đã bấm nút nhé."
    retry = retry_instruction(status)
    if retry:
        message = f"Mình chưa nhận được tín hiệu phù hợp cho {label}. " + retry
    if expected["boot_id"] != status.get("boot_id"):
        outcome, continue_ui = "session_changed", True
        message = "ESP32 đã khởi động lại nên mình cần đồng bộ bước học. Bạn xem hướng dẫn hiện tại rồi tiếp tục nhé."
    elif advanced and ((next_step is not None and (phase == next_step or (
        phase == "learn_retry" and event.get("step") == next_step
    ))) or (
        step == "off" and phase in {"idle", "learn_save"} and
        event.get("code") in {"PROFILE_LEARNED_SAVED", "PROFILE_SAVE_FAILED"}
    )):
        outcome, received, continue_ui = "received", True, True
        message = f"Đã thu được {label} rồi nhé."
        if phase == "learn_retry":
            message += " Bước tiếp theo đã hết thời gian chờ; bạn chọn Tiếp tục học để làm tiếp, không cần học lại mẫu vừa nhận."
        if step == "off":
            message += " Hồ sơ đã được lưu." if phase == "idle" else " Mình còn cần lưu hồ sơ, bạn chọn Thử lưu hồ sơ lại nhé."
    elif phase == "learn_raw" and event.get("step") == step:
        outcome, continue_ui = "raw_pending", True
        retry_label = "Chuẩn bị thu lại" if status.get("learning_reposition_supported") is True and step in TEMPERATURE_STEPS else "Thu lại"
        message = f"Mình có nhận được tín hiệu, nhưng chưa giải mã được trạng thái. Bạn đối chiếu thao tác trên remote rồi xác nhận mẫu hoặc chọn {retry_label} nhé."
    elif phase == "learn_reposition" and event.get("step") == step:
        outcome, continue_ui = "reposition", True
        message = "ESP32 đang tạm dừng thu để bạn đưa remote về mức trước đó."
    elif phase == "learn_retry" and event.get("step") == step:
        outcome, continue_ui = "timed_out", True
        message = "Mình chưa thu được mẫu phù hợp trước khi hết thời gian chờ. " + rejection_help(status)
    elif phase == step and event.get("code") == "LEARN_REJECTED":
        outcome = "rejected"
        message = rejection_help(status) + ("\n" + retry if retry else "")
    elif phase != step:
        outcome, continue_ui = "step_changed", True
        message = "Bước học trên ESP32 đã thay đổi. Mình sẽ đưa bạn đến hướng dẫn hiện tại để tiếp tục nhé."
    capture = status.get("capture") or {}
    baseline = expected.get("capture_sequence")
    signal_seen = (expected["boot_id"] == status.get("boot_id") and type(baseline) is int and
                   type(capture.get("sequence")) is int and capture.get("step") == step and
                   0 < (capture["sequence"] - baseline) % (1 << 32) < (1 << 31))
    target = temperature_step(status)
    power = power_step(status)
    target_text = (f"mẫu {target['target']}°C" if target and target["target"] is not None else
                   "mẫu TẮT" if power and power["target"] == "off" else
                   "mẫu BẬT" if power else "mẫu của bước này")
    signal_message = f"Đã thấy xung đến mắt thu, nhưng chưa xác nhận đúng {target_text}."
    if status.get('virtual_remote'):
        if received:
            message = f"Đã ghi {label} từ tín hiệu mẫu."
            if step == 'off':
                message += " Hồ sơ đã được lưu trong bản xem trước."
        elif outcome == 'waiting':
            message = "Chọn Bấm remote để tạo mẫu cho bước này, rồi chọn Đã bấm nút."
        else:
            message = "Bước học đã thay đổi. Hãy tiếp tục theo hướng dẫn hiện tại."
    return {"outcome": outcome, "received": received, "continue_ui": continue_ui,
            "signal_seen": signal_seen, "signal_message": signal_message,
            "read_only": True, "reason": rejection_reason(status), "message": message}


def answer_for_step(text, phase):
    """Return one setup action, or None so normal control parsing can continue."""
    answer = normalize(text)
    if answer.startswith("toi "):
        answer = answer[4:]
    if answer in CANCEL and phase != "idle":
        return "cancel_setup"
    if phase == "remote_choice":
        if answer in YES | {"con", "van con", "con remote", "co remote", "con remote goc", "co dieu khien"}:
            return "remote_yes"
        if answer in NO | {"mat", "mat roi", "mat remote", "khong con", "khong con remote", "khong co remote", "mat dieu khien"}:
            return "remote_no"
    elif phase == "prepare" and answer in READY | YES:
        return "learn_ready"
    elif phase == "fan_choice":
        if answer in YES | {"hoc quat", "hoc them quat", "hoc tiep"}:
            return "learn_fans"
        if answer in NO | {"bo qua", "bo qua quat", "khong hoc quat"}:
            return "learn_skip"
    elif phase == "learn_raw":
        if answer in YES | {"xac nhan", "dung thao tac", "dung nhu huong dan"}:
            return "learn_accept"
        if answer in NO | {"thu lai", "thu lai mau", "thu lai tin hieu", "thu lai remote"}:
            return "learn_reject"
    elif phase == "learn_retry" and answer in READY | YES | {"thu lai"}:
        return "learn_retry"
    elif phase in ("learn_save", "discover_save") and answer in READY | YES | {"luu", "luu lai", "thu lai"}:
        return phase
    elif phase == "discover_ready" and answer in READY | {"may dang tat", "may da tat", "da tat", "tat roi"}:
        return "discover_ready"
    elif phase == "discover_try" and answer in {"thu", "thu di", "phat thu", "phat thu on", "tiep", "tiep tuc", "san sang", "ok"}:
        return "discover_try"
    elif phase == "discover_feedback":
        if answer in YES | {"da bat", "bat roi", "may da bat", "may bat roi", "may chay roi"}:
            return "discover_yes"
        if answer in NO | {"chua bat", "van chua", "van chua bat", "may chua bat", "khong phan ung"}:
            return "discover_no"
        if answer in {"thu lai", "thu lai mau nay"}:
            return "discover_retry"
    return None


def step_message(status):
    return guidance_for(status)["text"]


def fan_label(value, fallback="AUTO"):
    return ("AUTO", "THẤP", "VỪA", "CAO")[value] if type(value) is int and 0 <= value <= 3 else fallback


def capture_observation(status):
    capture = status.get("capture") or {}
    decoded = capture.get("decoded")
    if not capture.get("semantic") or not isinstance(decoded, dict):
        return ""
    parts = ["BẬT" if decoded.get("power") else "TẮT"]
    if decoded.get("cool"):
        parts.append("COOL")
    temp = decoded.get("temperature")
    if type(temp) in (int, float) and 0 <= temp <= 50:
        parts.append(f"{temp:g}°C" if decoded.get("celsius") else f"{temp:g}°F")
    parts.append("quạt " + fan_label(decoded.get("fan"), "chưa rõ"))
    prefix = "Đã ghi tín hiệu mẫu ở trạng thái " if status.get('virtual_remote') else "Đã đọc trạng thái remote: "
    return prefix + ", ".join(parts) + "."


def guidance_for(status):
    phase = status.get("phase", "idle")
    start = status.get("learning_start_temperature", 25)
    if type(start) is not int or not 17 <= start <= 28:
        start = 25  # Compatibility with firmware that used a fixed 25C start.
    event = status.get("event") or {}
    baseline_fan = fan_label(status.get("learning_fan"))
    temperature = re.search(r"(\d+)\s*°C", event.get("message", ""))
    up_target = f", lên {temperature[1]}°C" if temperature else ""
    down_target = f", xuống {temperature[1]}°C" if temperature else ""
    prompts = {
        "remote_choice": "Bạn còn remote đang điều khiển được chiếc máy này không?\nChọn Có để học tín hiệu. Remote thay thế cũng dùng được nếu đã thử điều khiển đúng máy.\nChọn Không nếu đã mất remote; mình sẽ thử từng bộ mã có sẵn theo hãng/model và chờ bạn xác nhận.",
        "prepare": f"Vậy mình sẽ học tín hiệu từ remote của bạn.\n1. Trên remote chọn COOL (hình bông tuyết), {start}°C; chọn quạt AUTO nếu có. Mình sẽ đọc mức quạt thực tế từ lệnh bật, bạn giữ nguyên mức đó trong các bước nhiệt độ.\n2. Bấm OFF riêng hoặc POWER để tắt trên remote, giữ các cài đặt vừa chọn.\n3. Trên web bấm Remote đã sẵn sàng.\n4. Khi bot hiện Học lệnh bật, hướng remote vào mắt thu rồi bấm COOL nếu có nút COOL riêng, hoặc ON/POWER đúng một lần. Sau đó chọn Đã bấm nút trên web. Không dùng ON/OFF trong phần TIMER.\nChuỗi nhiệt độ: {start} → {start+1} → {start+2} → {start+1} → {start}°C. Đây là điểm bắt đầu học; khi điều khiển bạn có thể đặt mức khác mà hồ sơ hỗ trợ.",
        "on": "Mình đang chờ tín hiệu BẬT. Bạn hướng remote vào mắt thu, bấm nút bật làm mát: COOL nếu có nút riêng hoặc ON/POWER đúng một lần, rồi chọn Đã bấm nút trên web. Không dùng nút TIMER. Giữ remote bật để làm bước tăng nhiệt độ tiếp theo.",
        "temp_up_1": f"Mình đã nhận được lệnh bật. Giờ bạn tăng nhiệt độ một nấc{up_target} nhé.",
        "temp_up_2": f"Đã ghi lại lần tăng đầu tiên. Bạn tăng thêm một nấc nữa{up_target} nhé.",
        "temp_down_1": f"Hai lần tăng đã được ghi lại. Bây giờ bạn giảm nhiệt độ một nấc{down_target} nhé.",
        "temp_down_2": f"Đã nhận lần giảm đầu tiên. Bạn giảm thêm một nấc nữa{down_target} nhé.",
        "fan_choice": "Phần tăng giảm nhiệt độ đã xong. Bạn muốn học thêm quạt không? Bản hiện tại dùng bốn nhóm thấp, vừa, cao và AUTO; chưa lưu riêng mọi nấc của từng remote. Khi học, chọn đúng mức trên remote rồi dừng để thu, không cần mỗi bước chỉ bấm FAN một lần.",
        "fan_low": "Chọn mức quạt thấp thông thường trên remote, giữ COOL và nhiệt độ hiện tại. Nếu cần, bấm FAN chậm vài lần để tới đúng mức rồi dừng; không dùng chế độ yên lặng/Turbo thay cho mức quạt thường.",
        "fan_medium": "Đã ghi lại quạt thấp. Chọn mức quạt giữa trên remote rồi dừng để thu, giữ nguyên nhiệt độ. Remote ít nấc có thể không có mức giữa riêng; không xác nhận RAW để ép qua bước khi bot chưa nhận đúng.",
        "fan_high": "Đã nhận mức quạt vừa. Chọn mức quạt cao thông thường trên remote rồi dừng để thu, giữ nguyên nhiệt độ. Số thứ tự nấc cao phụ thuộc remote; không chuyển sang Turbo/Powerful.",
        "fan_auto": "Đã ghi lại quạt cao. Chọn biểu tượng AUTO hoặc chữ A của quạt rồi dừng để thu. AUTO là một chế độ riêng, không phải nấc số cuối cùng trên mọi remote.",
        "off": "Gần xong rồi. Bạn kiểm tra remote đang BẬT, rồi bấm nút OFF riêng hoặc POWER đúng một lần để TẮT. Không dùng OFF trong phần TIMER. Khi nhận đúng mẫu OFF, mình sẽ lưu hồ sơ.",
        "learn_raw": "Mình nhận được một tín hiệu nhưng chưa đọc được trạng thái của nó. Bạn kiểm tra xem màn hình remote có đúng thao tác vừa được yêu cầu không, rồi xác nhận mẫu hoặc chọn Thu lại nhé.",
        "learn_retry": "Đã hết lượt chờ 90 giây, bước học đang tạm dừng.\nBạn chọn Tiếp tục học trên web để bắt đầu lượt chờ mới, rồi mới bấm remote. Các lần bấm lúc đang tạm dừng chưa được ghi lại.",
        "learn_reposition": "Đã tạm dừng thu. Chuẩn bị remote rồi chọn Bắt đầu thu lại.",
        "learn_save": "Các mẫu đã học xong nhưng mình chưa lưu được hồ sơ. Bạn có thể bấm Thử lưu hồ sơ lại nhé.",
        "discover_save": "Bộ mã đã được bạn xác nhận, nhưng hồ sơ chưa lưu xong. Bạn bấm Thử lưu hồ sơ lại nhé.",
        "discover_ready": "Vậy mình sẽ thử bộ mã theo dòng máy bạn đã chọn. Bạn cấp điện, để điều hòa đang tắt và hướng LED vào mắt nhận nhé. Chuẩn bị xong, chọn Máy đang tắt.",
        "discover_try": "Mình đã chuẩn bị bộ mã để thử. Bạn bấm Phát thử ON khi sẵn sàng nhé.",
        "discover_feedback": "Mình vừa gửi lệnh bật. Điều hòa đã mở cánh gió hoặc chạy quạt chưa? Bạn chọn kết quả bên dưới giúp mình nhé.",
    }
    waiting = phase in {"on", "temp_up_1", "temp_up_2", "temp_down_1", "temp_down_2",
                        "fan_low", "fan_medium", "fan_high", "fan_auto", "off"}
    hint = "Đang chờ bạn bấm remote" if waiting else ""
    if waiting and event.get("code") == "LEARN_REJECTED":
        hint = rejection_help(status)
    text = prompts.get(phase) or event.get("message") or "Bạn chọn bước muốn làm tiếp nhé."
    if phase == "learn_raw":
        target = event.get("expected_temperature", start)
        fan = fan_label(status.get("learning_expected_fan"))
        power = "TẮT" if event.get("step") == "off" else "BẬT"
        retry_label = "Chuẩn bị thu lại" if status.get("learning_reposition_supported") is True and event.get("step") in TEMPERATURE_STEPS else "Thu lại"
        text = (f"Đã thu chuỗi xung nhưng chưa giải mã được trạng thái. Chỉ xác nhận nếu màn hình remote đúng "
                f"COOL, {target}°C, quạt {fan}, {power}. Nếu khác, chọn {retry_label} và chuẩn bị đúng trạng thái trước. "
                "Hồ sơ RAW chỉ phát lại tổ hợp đã học; chưa thể tạo lệnh cho mọi nhiệt độ từ các mẫu này.")
    temperature = temperature_step(status)
    if temperature and temperature["target"] is not None:
        if phase in TEMPERATURE_STEPS:
            prefix = {"temp_up_1": "Mình đã nhận được lệnh bật.", "temp_up_2": "Đã ghi mẫu tăng lần đầu.",
                      "temp_down_1": "Hai mẫu tăng đã được ghi nhận.", "temp_down_2": "Đã ghi mẫu giảm lần đầu."}[phase]
            text = f"{prefix} Bước này cần thu đúng {temperature['target']}°C. {temperature['action']} Giữ COOL và quạt {baseline_fan} đã đọc ở lệnh bật."
        elif phase == "learn_reposition":
            text = (f"Đã tạm dừng thu. Đưa remote về {temperature['before']}°C, giữ COOL và quạt {baseline_fan}. "
                    f"Chọn “Bắt đầu thu lại” trên web rồi hướng remote vào mắt thu. {temperature['action']}")
        if hint and event.get("code") == "LEARN_REJECTED":
            hint += "\n" + temperature["retry"]
    if phase == "remote_choice" and event.get("code") == "NO_CATALOG_CANDIDATE":
        text = ("Danh mục hiện chưa có bộ mã phát phù hợp với lựa chọn này. Bạn có thể chọn lại theo hãng nếu chưa chắc model. "
                "Nếu hãng cũng chưa có bộ mã, hãy xem tem dàn lạnh để tìm đúng dòng máy, bổ sung bộ mã phù hợp "
                "hoặc học từ remote mượn/thay thế đã điều khiển được máy. Chọn Có khi bạn có remote dùng được; "
                "mình chưa thể tạo mã mới chỉ từ tên máy khi đã mất remote.")
    if phase == "discover_try" and event.get("code") == "DISCOVERY_CANDIDATE":
        candidate = event.get("message", "").split("Gõ discover try", 1)[0].strip()
        text += "\n\n" + candidate
    remote_setup = None
    if phase in {"prepare", "on"} or phase == "learn_retry" and event.get("step") == "on":
        remote_setup = {"mode": "COOL", "fan": "AUTO nếu có; bot tự đọc", "temperature": start,
                        "power": "TẮT → bấm nút bật COOL/ON/POWER một lần" if phase == "on" else "TẮT trên remote",
                        "path": "ON → tăng 1°C → tăng 1°C → giảm 1°C → giảm 1°C → quạt tùy chọn → OFF"}
    elif phase == "learn_reposition" and temperature and temperature["before"] is not None:
        remote_setup = {"title": "Chuẩn bị remote", "mode": "COOL", "fan": baseline_fan,
                        "temperature": temperature["before"], "power": "Giữ remote BẬT", "path": ""}
    elif temperature and temperature["target"] is not None:
        remote_setup = {"mode": "COOL", "fan": baseline_fan, "temperature": temperature["target"],
                        "before_temperature": temperature["before"], "power": "Giữ remote BẬT", "path": ""}
    power = power_step(status)
    if power and power["target"] == "off":
        remote_setup = {"title": "Mẫu cần thu: TẮT (OFF)", "mode": None, "fan": None,
                        "temperature": None, "power": "Remote đang BẬT → OFF/POWER một lần → TẮT", "path": ""}
    if status.get('virtual_remote'):
        if phase == 'remote_choice':
            text = event.get('message') or 'Bạn muốn học mã remote cho hồ sơ này? Chọn Có để bắt đầu.'
        elif phase == 'prepare':
            text = f'Mẫu ban đầu dùng COOL, quạt AUTO và {start}°C. Chọn Remote đã sẵn sàng để bắt đầu học lệnh bật.'
        elif phase == 'fan_choice':
            text = 'Đã ghi đủ bốn bước tăng giảm nhiệt độ. Bạn có muốn học thêm các mức quạt không?'
        elif waiting:
            label = LEARNING_STEPS[phase][1]
            target = f" ở {temperature['target']}°C" if temperature and temperature['target'] is not None else ''
            text = f'Chọn Bấm remote để tạo mẫu cho {label}{target}. Sau đó chọn Đã bấm nút để xác nhận và sang bước tiếp theo.'
            hint = 'Đang chờ thao tác trên remote.'
    return {"text": text, "waiting": waiting, "hint": hint, "reason": rejection_reason(status), "observed": capture_observation(status),
            "remote_setup": remote_setup, "temperature_step": temperature, "power_step": power}
