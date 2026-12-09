"""Natural Vietnamese commands through the real web against an isolated ESP fake."""
from http.server import ThreadingHTTPServer
import os
from pathlib import Path
import tempfile
import threading

from playwright.sync_api import expect, sync_playwright
from app import Controller, make_server
from browser_multi import SmartIR


def run():
    with tempfile.TemporaryDirectory() as tmp:
        esp = ThreadingHTTPServer(("127.0.0.1", 0), SmartIR)
        controller = Controller(Path(tmp) / "config.json")
        controller.config.update(mode="hardware", device_url=f"http://127.0.0.1:{esp.server_port}",
                                 api_key="test-key-12345678")
        server = make_server(0, controller)
        for http in (esp, server):
            threading.Thread(target=http.serve_forever, daemon=True).start()
        try:
            with sync_playwright() as p:
                browser = p.chromium.launch(channel="chrome", headless=True)
                for width, height in ((1440, 1000), (390, 844)):
                    esp.commands, esp.phase, esp.sequence, esp.temp, esp.power = [], "idle", 1, 26, True
                    esp.capabilities, esp.fan = None, 0
                    page = browser.new_page(viewport={"width": width, "height": height})
                    errors = []
                    page.on("pageerror", lambda error: errors.append(str(error)))
                    page.goto(f"http://127.0.0.1:{server.server_port}")
                    page.get_by_text("Đã kết nối", exact=True).first.wait_for()
                    page.locator("#chat-start-control").click()
                    expect(page.locator('#chat-workflow[data-view="control"]')).to_be_visible()

                    def send(text):
                        page.locator("#chat-input").fill(text)
                        with page.expect_response(lambda r: r.url.endswith("/api/chat") and r.request.method == "POST") as pending:
                            page.locator("#send").click()
                        reply = pending.value.json()
                        expect(page.locator("#send")).to_be_enabled()
                        return reply

                    reply = send("Chỉnh về nhiệt độ 18")
                    assert reply["ok"] and len(esp.commands) == 1
                    assert (esp.commands[0]["action"], esp.commands[0]["value"]) == ("temperature", "18")
                    expect(page.locator("#temperature")).to_have_text("18")
                    expect(page.locator("#messages")).to_contain_text("26°C về 18°C")
                    expect(page.locator("#chat-workflow")).to_have_count(0)
                    expect(page.locator("#messages > .message.assistant").last).to_be_in_viewport()
                    target = os.environ.get("SMARTIR_SCREENSHOT_DIR")
                    if target:
                        Path(target).mkdir(parents=True, exist_ok=True)
                        page.screenshot(path=str(Path(target) / f"natural-chat-{width}.png"), full_page=True)

                    for text, action, value, target in (
                        ("tôi muốn giảm nhiệt độ 17", "temperature", "17", 17),
                        ("chỉnh về 23", "temperature", "23", 23),
                        ("chỉnh về nhiệt độ mức 28", "temperature", "28", 28),
                        ("chỉnh về mức 18", "temperature", "18", 18),
                        ("tăng hai độ nhé", "adjust_temperature", "2", 20),
                        ("giảm xuống 18 độ", "temperature", "18", 18),
                        ("đang ở 26 độ, muốn xuống 18 đi", "temperature", "18", 18),
                        ("chỉnh quạt về tự động", "fan", "0", 18),
                    ):
                        count = len(esp.commands)
                        reply = send(text)
                        assert reply["ok"] and len(esp.commands) == count + 1, (text,reply.get("message"),len(esp.commands),count)
                        assert (esp.commands[-1]["action"], esp.commands[-1]["value"]) == (action, value)
                        expect(page.locator("#temperature")).to_have_text(str(target))

                    count = len(esp.commands)
                    for text in ("đừng chỉnh về 18", "chỉnh về 18 được không", "chỉnh về 18 rồi tắt",
                                 "auto", "manual", "nóng quá"):
                        assert not send(text)["ok"]
                    assert send("trạng thái")["ok"]
                    assert len(esp.commands) == count

                    esp.capabilities = {"backend":"raw", "temp_min":17, "temp_max":30, "fan_mask":1,
                                        "power_policy":"raw_observed_only", "raw_needs_carrier":False,
                                        "baseline":{"temperature":25,"fan":0},
                                        "states":[{"power":True,"temperature":t,"fan":0} for t in (25,26,27)]}
                    esp.temp = 26
                    page.reload()
                    page.locator("#chat-start-control").click()
                    expect(page.locator("#chat-workflow")).to_contain_text("chỉ dùng được những tổ hợp")
                    reply = send("chỉnh về nhiệt độ mức 18")
                    assert not reply["ok"] and "RAW chỉ phát lại" in reply["message"]
                    assert len(esp.commands) == count

                    esp.capabilities = {"backend":"native", "temp_min":18, "temp_max":30, "fan_mask":1,
                                        "power_policy":"needs_power_sync"}
                    esp.power = None
                    page.reload()
                    page.locator("#chat-start-control").click()
                    flow = page.locator("#chat-workflow")
                    expect(flow).to_contain_text("18–30°C")
                    flow.get_by_role("button", name="Máy đang bật", exact=True).click()
                    expect(flow.get_by_role("button", name="Máy đang bật", exact=True)).to_have_count(0)
                    assert len(esp.commands) == count+1 and esp.commands[-1]["action"] == "sync_on"
                    assert not send("quạt vừa")["ok"]
                    assert not send("chỉnh về mức 17")["ok"]
                    assert len(esp.commands) == count+1
                    assert page.evaluate("document.documentElement.scrollWidth === innerWidth")
                    assert not errors, errors
                    page.close()
                browser.close()
                print("PASS desktop/phone natural targets, RAW states, native limits, power synchronization without IR, fan Auto and unsupported modes; fake ESP only")
        finally:
            for http in (server, esp):
                http.shutdown()
                http.server_close()


if __name__ == "__main__":
    run()
