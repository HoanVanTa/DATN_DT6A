"""Confirm keyword choices and selected learning start through the web UI."""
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
        esp=ThreadingHTTPServer(("127.0.0.1",0),SmartIR)
        controller=Controller(Path(tmp)/"config.json")
        controller.config.update(mode="hardware",device_url=f"http://127.0.0.1:{esp.server_port}",api_key="test-key-12345678")
        server=make_server(0,controller)
        for http in (esp,server):threading.Thread(target=http.serve_forever,daemon=True).start()
        try:
            with sync_playwright() as p:
                browser=p.chromium.launch(channel="chrome",headless=True)
                for width,height in ((1440,1000),(390,844)):
                    esp.commands,esp.phase,esp.sequence,esp.temp,esp.power=[],"idle",1,26,True
                    esp.selected_slot,esp.start_temperature=0,26
                    page=browser.new_page(viewport={"width":width,"height":height})
                    errors=[];page.on("pageerror",lambda error:errors.append(str(error)))
                    page.goto(f"http://127.0.0.1:{server.server_port}")
                    page.get_by_text("Đã kết nối",exact=True).first.wait_for()

                    def send(text):
                        page.locator("#chat-input").fill(text)
                        with page.expect_response(lambda r:r.url.endswith("/api/chat") and r.request.method=="POST") as pending:
                            page.locator("#send").click()
                        reply=pending.value.json()
                        expect(page.locator("#send")).to_be_enabled()
                        return reply

                    reply=send("chinh nhit do 24")
                    assert not reply["ok"] and reply["suggestions"] and esp.commands==[]
                    choices=page.locator(".command-choices").last
                    button=choices.get_by_role("button",name="Đặt 24°C · bật làm mát",exact=True)
                    expect(button).to_be_in_viewport()
                    target=os.environ.get("SMARTIR_SCREENSHOT_DIR")
                    if target:
                        Path(target).mkdir(parents=True,exist_ok=True)
                        page.screenshot(path=str(Path(target)/f"command-choice-{width}.png"),full_page=True)
                    with page.expect_response(lambda r:r.url.endswith("/api/chat") and r.request.method=="POST") as confirmed:
                        button.click()
                        button.dispatch_event("click")  # Busy/resolved guard also handles a repeated event.
                    assert confirmed.value.json()["ok"]
                    expect(page.locator("#send")).to_be_enabled()
                    expect(button).to_be_disabled()
                    assert [(c["action"],c["value"]) for c in esp.commands]==[("temperature","24")]
                    assert not send("đừng tắt điều hòa")["suggestions"]
                    reply=send("nóng quá")
                    assert len(reply["suggestions"])==2 and len(esp.commands)==1
                    esp.selected_slot=1
                    with page.expect_response(lambda r:r.url.endswith("/api/chat") and r.request.method=="POST") as changed:
                        page.locator(".command-choices").last.get_by_role("button",name="Giảm 1°C",exact=True).click()
                    assert not changed.value.json()["ok"] and len(esp.commands)==1
                    expect(page.locator("#send")).to_be_enabled()

                    esp.selected_slot=0
                    page.reload()
                    page.locator("#chat-create-profile").click()
                    form=page.locator("#chat-profile-form")
                    expect(form.locator('[name="start_temperature"]')).to_have_value("26")
                    form.locator('[name="start_temperature"]').fill("27")
                    expect(form.locator('[data-start-temperature-note]')).to_contain_text("27 → 28 → 29")
                    form.locator('[name="brand"]').select_option("Funiki")
                    form.locator('[name="name"]').fill("Máy thử")
                    form.get_by_role("button",name="Bắt đầu thiết lập",exact=True).click()
                    page.locator("#chat-workflow").get_by_role("button",name="Có",exact=True).click()
                    flow=page.locator("#chat-workflow")
                    expect(flow.locator(".remote-setup")).to_contain_text("27°C")
                    expect(flow).to_contain_text("27 → 28 → 29 → 28 → 27")
                    assert esp.commands[-2]["action"]=="setup_start" and esp.commands[-2]["start_temperature"]=="27"
                    assert esp.commands[-1]["action"]=="remote_yes"
                    assert len(esp.commands)==3
                    page.reload()
                    page.locator("#chat-resume-learning").click()
                    expect(page.locator("#chat-workflow .remote-setup")).to_contain_text("27°C")
                    assert page.evaluate("document.documentElement.scrollWidth===innerWidth")
                    assert not errors,errors
                    page.close()
                browser.close()
                print("PASS desktop/phone: suggestions emit no IR, choice emits once, stale profile blocked, learning default26/custom27 survives reload")
        finally:
            for http in (server,esp):http.shutdown();http.server_close()


if __name__=="__main__":run()
