#!/usr/bin/env python3
"""Compile the real portal asset and exercise it offline in headless Chromium."""

import argparse
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

from playwright.sync_api import expect, sync_playwright

ROOT = Path(__file__).resolve().parents[1]
ARTIFACTS = ROOT / ".superpowers/sdd/manual-ap-smart-portal/page-worker"
ORIGIN = "http://127.0.0.1:8765"
ATTACK = '<img src=x onerror="window.ssidExecuted=1">'
OPTIONS = None


class PortalApi:
    """Only the device HTTP boundary is replaced; HTML/JS is compiled production code."""

    def __init__(self, html):
        self.html = html
        self.config = {
            "wifi_ssid": "客厅网络",
            "wifi_password_saved": True,
            "mqtt_host": "192.168.1.10",
            "mqtt_port": 1883,
            "mqtt_user": "gateway",
            "mqtt_password_saved": True,
            "topic_prefix": "ac",
            "device_name": "ac-gateway",
            "brand": "0A",
            "brand_groups": [
                {"name": "格力", "first": 0x00, "last": 0x03},
                {"name": "美的", "first": 0x10, "last": 0x12},
                {"name": "松下", "first": 0xA0, "last": 0xA1},
            ],
        }
        self.status = {
            "wifi_connected": False,
            "wifi_pending": False,
            "portal_persistent": True,
            "seconds": 0,
            "ip": "",
            "result": "idle",
            "message": "Setup AP open",
            "request_id": "",
        }
        self.networks = [
            {"ssid": "客厅网络", "rssi": -43, "secure": True},
            {"ssid": "书房 2.4G", "rssi": -67, "secure": True},
            {"ssid": "访客开放网络", "rssi": -82, "secure": False},
            {"ssid": ATTACK, "rssi": -73, "secure": True},
        ]
        self.scan_states = ["scanning", "ready"]
        self.scan_requests = []
        self.posts = []
        self.external = []
        self.status_requests = 0
        self.config_code = 200
        self.status_code = 200
        self.scan_code = 200
        self.scan_message = "WiFi scan failed; refresh to retry"
        self.save_code = 200
        self.save_abort = False
        self.save_accept = True
        self.save_text = "App settings saved. Testing WiFi; old credentials retained until success."

    def route(self, route):
        request = route.request
        url = urlsplit(request.url)
        if f"{url.scheme}://{url.netloc}" != ORIGIN:
            self.external.append(request.url)
            route.abort()
            return
        if url.path == "/":
            route.fulfill(status=200, content_type="text/html; charset=utf-8", body=self.html)
        elif url.path == "/api/config":
            route.fulfill(status=self.config_code, json=self.config)
        elif url.path == "/api/status":
            self.status_requests += 1
            route.fulfill(status=self.status_code, json=self.status)
        elif url.path == "/api/scan":
            self.scan_requests.append(parse_qs(url.query))
            state = self.scan_states[0]
            if len(self.scan_states) > 1:
                self.scan_states.pop(0)
            route.fulfill(
                status=self.scan_code,
                json={
                    "state": state,
                    "networks": self.networks if state == "ready" else [],
                    "message": self.scan_message if state == "error" else "",
                },
            )
        elif url.path == "/save":
            self.posts.append(parse_qs(request.post_data or "", keep_blank_values=True))
            if self.save_code == 200 and self.save_accept:
                brand = self.posts[-1].get("brand", [""])[0]
                if brand:
                    self.config["brand"] = brand.upper()
                brokers = self.posts[-1].get("mqtt_host", [""])[0]
                if brokers:
                    self.config["mqtt_host"] = brokers
                mqtt_only = brokers and not any(k.startswith("wifi_") for k in self.posts[-1])
                self.status.update(
                    result="saved" if mqtt_only else "testing",
                    wifi_pending=not mqtt_only,
                    message="Settings saved" if mqtt_only else "Testing WiFi; old config kept",
                    request_id=self.posts[-1].get("request_id", [""])[0],
                )
            if self.save_abort:
                route.abort()
                return
            route.fulfill(status=self.save_code, content_type="text/plain", body=self.save_text)
        else:
            route.fulfill(status=404, body="Not found")


class PortalBrowserTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        ARTIFACTS.mkdir(parents=True, exist_ok=True)
        compiler = shutil.which(OPTIONS.compiler)
        if not compiler:
            raise RuntimeError(f"C++ compiler not found: {OPTIONS.compiler}")
        # Keep temporary exports in this worker's artifact directory, never in the source tree.
        with tempfile.TemporaryDirectory(prefix="page-export-", dir=ARTIFACTS) as temporary:
            build = Path(temporary)
            fixture = build / "export.cpp"
            fixture.write_text(
                '#include <cstdio>\n#include "portal_page.h"\n'
                "int main() { return std::fputs(portal_page_html(), stdout) < 0; }\n",
                encoding="utf-8",
            )
            executable = build / ("export.exe" if os.name == "nt" else "export")
            subprocess.run(
                [
                    compiler,
                    "-std=c++17",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-I",
                    str(ROOT / "src"),
                    str(fixture),
                    str(ROOT / "src/portal_page.cpp"),
                    "-o",
                    str(executable),
                ],
                check=True,
                capture_output=True,
            )
            cls.html = subprocess.check_output([str(executable)]).decode("utf-8")
        cls.playwright = sync_playwright().start()
        channel = OPTIONS.browser_channel
        if channel is None and not Path(cls.playwright.chromium.executable_path).is_file():
            # Reuse an installed Chromium browser without downloading anything.
            if (
                Path(os.environ.get("PROGRAMFILES", "")) / "Google/Chrome/Application/chrome.exe"
            ).is_file():
                channel = "chrome"
            elif (
                Path(os.environ.get("PROGRAMFILES(X86)", ""))
                / "Microsoft/Edge/Application/msedge.exe"
            ).is_file():
                channel = "msedge"
        cls.browser = cls.playwright.chromium.launch(headless=True, channel=channel)

    @classmethod
    def tearDownClass(cls):
        cls.browser.close()
        cls.playwright.stop()

    def setUp(self):
        self.context = self.browser.new_context(
            viewport={"width": 360, "height": 800},
            device_scale_factor=1,
            reduced_motion="reduce",
        )
        self.api = PortalApi(self.html)
        self.page = self.context.new_page()
        self.errors = []
        self.page.on("pageerror", lambda error: self.errors.append(str(error)))
        self.page.route("**/*", self.api.route)

    def tearDown(self):
        try:
            self.assertEqual(self.api.external, [], "The captive page must work without Internet")
            self.assertEqual(self.errors, [], "Uncaught page errors")
        finally:
            self.context.close()

    def open(self):
        self.page.goto(ORIGIN, wait_until="networkidle")

    def ready(self):
        self.open()
        expect(self.page.get_by_role("radio", name="书房 2.4G", exact=False)).to_be_visible()

    def select_study(self):
        self.page.get_by_role("radio", name="书房 2.4G", exact=False).check()

    def save(self):
        self.page.get_by_role("button", name="保存设置", exact=True).click()
        expect(self.page.locator("#save-message")).to_contain_text("正在")
        self.assertEqual(len(self.api.posts), 1)

    def save_mqtt(self):
        self.page.locator("#save-button").click()
        expect(self.page.locator("#save-message")).to_contain_text("设置已保存")
        expect(self.page.locator("#save-button")).to_be_enabled()
        expect(self.page.locator("#connection-state")).not_to_contain_text("正在测试")

    def test_mobile_async_scan_selects_network_and_shows_signal_and_saved_hint(self):
        # Break caught: never polling an async scan, or failing to connect a row to the payload.
        self.api.scan_states = ["scanning", "busy", "ready"]
        self.ready()
        expect(self.page.get_by_role("heading", name="连接家庭 Wi-Fi")).to_be_visible()
        expect(self.page.locator("#saved-network")).to_contain_text("客厅网络")
        expect(self.page.locator("#networks")).to_contain_text("-67 dBm")
        expect(self.page.locator("#networks")).to_contain_text("加密")
        self.assertGreaterEqual(len(self.api.scan_requests), 3)
        self.assertTrue(all(not query for query in self.api.scan_requests))
        self.select_study()
        self.page.get_by_label("Wi-Fi 密码", exact=True).fill("test-pass-123")
        self.save()
        self.assertEqual(self.api.posts[0]["wifi_ssid"], ["书房 2.4G"])
        self.assertEqual(self.api.posts[0]["wifi_pass"], ["test-pass-123"])
        self.assertNotIn("wifi_open", self.api.posts[0])
        self.assertLessEqual(self.page.evaluate("document.documentElement.scrollWidth"), 360)

    def test_desktop_advanced_settings_preserve_passwords_and_do_not_clear_wifi(self):
        # Break caught: default open-network checkbox wiping a saved credential on MQTT-only save.
        self.page.set_viewport_size({"width": 1280, "height": 900})
        self.ready()
        expect(self.page.locator("details")).not_to_have_attribute("open", "")
        self.page.get_by_text("高级设置", exact=False).click()
        expect(self.page.get_by_label("MQTT 服务器", exact=True)).to_have_value("192.168.1.10")
        expect(self.page.get_by_label("空调品牌代码", exact=True)).to_have_value("0A")
        expect(self.page.get_by_label("Wi-Fi 密码", exact=True)).to_have_value("")
        expect(self.page.get_by_label("MQTT 密码", exact=True)).to_have_value("")
        self.page.get_by_label("MQTT 服务器", exact=True).fill("192.168.1.88")
        self.save_mqtt()
        post = self.api.posts[0]
        self.assertEqual(post["mqtt_host"], ["192.168.1.88"])
        self.assertEqual(post.get("wifi_ssid", [""]), [""])
        self.assertEqual(post.get("wifi_pass", [""]), [""])
        self.assertEqual(post.get("mqtt_pass", [""]), [""])
        self.assertNotIn("wifi_open", post)

    def test_hotspot_edits_backups_without_resubmitting_wifi_or_passwords(self):
        self.api.config["mqtt_host"] = "192.168.1.27; old.example:1884 third.example"
        self.api.status.update(
            wifi_connected=True, mqtt_connected=True, mqtt_endpoint="old.example", mqtt_port=1884
        )
        self.open()
        self.page.locator("summary").click()
        expect(self.page.get_by_label("MQTT 服务器", exact=True)).to_have_value("192.168.1.27")
        first = self.page.get_by_label("备用地址 1", exact=True)
        expect(first).to_have_value("old.example:1884")
        status = self.page.locator("#mqtt-state")
        expect(status).to_contain_text("已连接")
        expect(status).to_contain_text("old.example:1884")
        first.fill("  backup.example:1885  ")
        add = self.page.get_by_role("button", name="添加备用地址")
        add.click()
        self.page.get_by_label("备用地址 3", exact=True).fill("fourth.example")
        expect(add).to_be_disabled()
        self.page.get_by_role("button", name="移除备用地址 2").click()
        expect(add).to_be_enabled()
        expect(self.page.get_by_label("备用地址 2", exact=True)).to_have_value("fourth.example")
        self.assertTrue(self.page.evaluate("document.documentElement.scrollWidth <= innerWidth"))
        self.save_mqtt()
        self.assertEqual(set(self.api.posts[0]), {"mqtt_host", "request_id"})
        self.assertEqual(
            self.api.posts[0]["mqtt_host"], ["192.168.1.27,backup.example:1885,fourth.example"]
        )
        first.fill("draft.example")
        self.api.status.update(mqtt_connected=False, mqtt_endpoint="192.168.1.27", mqtt_port=1883)
        expect(status).to_contain_text("未连接")
        expect(first).to_have_value("draft.example")
        self.page.reload(wait_until="networkidle")
        self.page.locator("details").evaluate("details => details.open = true")
        expect(first).to_have_value("backup.example:1885")
        self.page.get_by_role("button", name="移除备用地址 1").click()
        self.page.get_by_role("button", name="移除备用地址 1").click()
        self.save_mqtt()
        self.assertEqual(self.api.posts[1]["mqtt_host"], ["192.168.1.27"])

    def test_first_boot_hotspot_allows_mqtt_edits_before_wifi_setup(self):
        self.api.config.update(wifi_ssid="", wifi_password_saved=False, mqtt_host="")
        self.api.status.update(portal_persistent=False, seconds=175)
        self.open()
        self.page.locator("summary").click()
        self.page.get_by_label("MQTT 服务器", exact=True).fill("192.168.1.27")
        add = self.page.get_by_role("button", name="添加备用地址")
        expect(add).to_be_visible()
        add.click()
        self.page.get_by_label("备用地址 1", exact=True).fill("spare.lan:1884")
        self.save_mqtt()
        self.assertEqual(set(self.api.posts[0]), {"request_id", "mqtt_host"})
        self.assertEqual(self.api.posts[0]["mqtt_host"], ["192.168.1.27,spare.lan:1884"])

    def test_new_backup_row_survives_an_earlier_mqtt_save(self):
        self.open()
        self.page.locator("summary").click()
        self.page.locator("#mqtt-host").fill("primary.lan")
        pending = []
        self.page.route("**/save", lambda route: pending.append(route), times=1)
        with self.page.expect_request("**/save"):
            self.page.locator("#save-button").click()
        self.page.locator("#mqtt-add").click()
        self.api.route(pending[0])
        expect(self.page.locator("#save-message")).to_contain_text("设置已保存")
        backup = self.page.get_by_label("备用地址 1", exact=True)
        expect(backup).to_be_focused()
        backup.fill("spare.lan")
        self.save_mqtt()
        self.assertEqual(self.api.posts[-1]["mqtt_host"], ["primary.lan,spare.lan"])

    def test_mqtt_dns_timeout_does_not_lock_the_hotspot_form(self):
        # A failed DNS lookup can hold the ESP32 network task for 15 seconds.
        self.page.clock.install()
        pending = []
        self.page.route("**/api/config", lambda route: pending.append(route))
        with self.page.expect_request("**/api/config"):
            self.page.goto(ORIGIN, wait_until="load")
        self.page.clock.fast_forward(15000)
        self.api.route(pending[0])
        expect(self.page.locator("#save-button")).to_be_enabled()
        self.page.locator("summary").click()
        expect(self.page.locator("#mqtt-host")).to_have_value("192.168.1.10")

    def test_brand_picker_restores_exact_codes_and_posts_only_the_edit(self):
        self.api.config["brand"] = "00"
        self.open()
        self.page.locator("summary").click()
        picker = self.page.get_by_role("combobox", name="空调品牌与码组")
        expect(picker).to_have_value("00")
        expect(picker.locator("option:checked")).to_contain_text("格力")
        self.assertEqual(
            picker.locator("option").evaluate_all("options => options.map(o => o.value)"),
            ["00", "01", "02", "03", "10", "11", "12", "A0", "A1", "custom"],
        )
        expect(picker.locator('option[value="12"]')).to_contain_text("美的 · 12")
        picker.select_option("A1")
        self.save()
        self.assertEqual(set(self.api.posts[0]), {"brand", "request_id"})
        self.assertEqual(self.api.posts[0]["brand"], ["A1"])

        self.api.status.update(wifi_connected=True, wifi_pending=False, result="saved")
        self.page.reload(wait_until="networkidle")
        self.page.locator("details").evaluate("details => details.open = true")
        expect(picker.locator("option:checked")).to_have_text("松下 · A1")

    def test_custom_brand_is_preserved_and_can_be_edited_or_replaced(self):
        self.api.config["brand"] = "FF"
        self.ready()
        self.page.locator("summary").click()
        picker = self.page.get_by_role("combobox", name="空调品牌与码组")
        code = self.page.get_by_label("空调品牌代码", exact=True)
        expect(picker).to_have_value("custom")
        expect(code).to_have_value("FF")
        self.page.get_by_label("设备名称").fill("other-name")
        self.save()
        self.assertNotIn("brand", self.api.posts[0])
        self.api.status.update(wifi_pending=False, result="saved", message="Settings saved")
        expect(self.page.locator("#save-message")).to_contain_text("设置已保存")
        picker.select_option("02")
        expect(code).to_be_hidden()
        picker.select_option("custom")
        expect(code).to_have_value("FF")
        code.fill("G1")
        self.page.get_by_role("button", name="保存设置", exact=True).click()
        self.assertEqual(len(self.api.posts), 1)
        code.fill("ef")
        self.page.get_by_role("button", name="保存设置", exact=True).click()
        self.assertEqual(len(self.api.posts), 2)
        self.assertEqual(set(self.api.posts[1]), {"brand", "request_id"})
        self.assertEqual(self.api.posts[1]["brand"][0].upper(), "EF")

    def test_other_field_save_preserves_concurrent_oled_brand(self):
        self.api.config["brand"] = "00"
        self.open()
        self.page.locator("summary").click()
        self.api.config["brand"] = "11"  # OLED changes the device after this page loaded.
        self.page.get_by_label("设备名称").fill("renamed")
        self.save()
        self.assertNotIn("brand", self.api.posts[0])
        self.api.status.update(wifi_pending=False, result="saved", message="Settings saved")
        self.page.reload(wait_until="networkidle")
        self.page.locator("details").evaluate("details => details.open = true")
        picker = self.page.get_by_role("combobox", name="空调品牌与码组")
        expect(picker.locator("option:checked")).to_have_text("美的 · 11")
        self.api.config["brand"] = "12"
        picker.select_option("03")
        picker.select_option("11")  # Undoing a selection also leaves the device brand alone.
        self.page.get_by_label("设备名称").fill("renamed-again")
        self.page.get_by_role("button", name="保存设置", exact=True).click()
        self.assertNotIn("brand", self.api.posts[1])

    def test_open_network_requires_explicit_user_choice_before_clearing_password(self):
        # Break caught: open selection being submitted with an old password instead of explicit clear.
        self.ready()
        self.page.get_by_role("radio", name="访客开放网络", exact=False).check()
        expect(self.page.get_by_label("无密码网络（清除已保存密码）")).to_be_checked()
        expect(self.page.locator("#wifi-security-hint")).to_contain_text("清除")
        self.save()
        self.assertEqual(self.api.posts[0]["wifi_open"], ["1"])
        self.assertEqual(self.api.posts[0]["wifi_ssid"], ["访客开放网络"])

    def test_hidden_manual_ssid_password_visibility_and_secure_choice_reset_open(self):
        # Break caught: manual SSID not being used, or open mode leaking into a later secure choice.
        self.ready()
        self.page.get_by_role("radio", name="访客开放网络", exact=False).check()
        self.select_study()
        expect(self.page.get_by_label("无密码网络（清除已保存密码）")).not_to_be_checked()
        self.page.get_by_role("radio", name="手动输入 / 隐藏网络").check()
        self.page.get_by_label("网络名称 (SSID)", exact=True).fill("隐藏的家 & <网络>")
        password = self.page.get_by_label("Wi-Fi 密码", exact=True)
        password.fill("secret-manual")
        self.page.get_by_role("button", name="显示 Wi-Fi 密码", exact=True).click()
        expect(password).to_have_attribute("type", "text")
        self.page.get_by_role("button", name="隐藏 Wi-Fi 密码", exact=True).click()
        expect(password).to_have_attribute("type", "password")
        self.save()
        self.assertEqual(self.api.posts[0]["wifi_ssid"], ["隐藏的家 & <网络>"])
        self.assertEqual(self.api.posts[0]["wifi_pass"], ["secret-manual"])
        self.assertNotIn("wifi_open", self.api.posts[0])

    def test_refresh_preserves_manual_input_and_only_explicit_call_uses_refresh(self):
        # Break caught: refresh=1 on every poll, or re-rendering wiping a user's in-progress form.
        self.ready()
        self.page.get_by_role("radio", name="手动输入 / 隐藏网络").check()
        self.page.get_by_label("网络名称 (SSID)", exact=True).fill("尚未保存")
        self.page.get_by_label("Wi-Fi 密码", exact=True).fill("keep-typing")
        self.api.scan_states = ["scanning", "ready"]
        self.page.get_by_role("button", name="刷新网络", exact=True).click()
        expect(self.page.locator("#scan-message")).to_contain_text("找到")
        expect(self.page.get_by_label("网络名称 (SSID)", exact=True)).to_have_value("尚未保存")
        expect(self.page.get_by_label("Wi-Fi 密码", exact=True)).to_have_value("keep-typing")
        expect(self.page.get_by_role("radio", name="手动输入 / 隐藏网络")).to_be_checked()
        self.assertEqual(sum(query == {"refresh": ["1"]} for query in self.api.scan_requests), 1)

    def test_http_200_is_not_success_and_delayed_failure_keeps_typed_values(self):
        # Break caught: showing success on POST 200 rather than the final status.result.
        self.ready()
        self.select_study()
        self.page.get_by_label("Wi-Fi 密码", exact=True).fill("wrong-but-kept")
        self.save()
        expect(self.page.locator("#save-message")).not_to_contain_text("连接成功")
        self.api.status.update(
            result="failed", wifi_pending=False, message="WiFi failed; old config kept"
        )
        expect(self.page.locator("#save-message")).to_contain_text("连接失败", timeout=6000)
        expect(self.page.locator("#save-message")).to_contain_text("原有")
        expect(self.page.get_by_label("Wi-Fi 密码", exact=True)).to_have_value("wrong-but-kept")
        expect(self.page.get_by_role("button", name="保存设置", exact=True)).to_be_enabled()

    def test_delayed_saved_result_shows_success_only_after_verified_status(self):
        # Break caught: never finishing a save or replacing a form with status/config data.
        self.ready()
        self.select_study()
        self.save()
        self.api.status.update(
            result="saved",
            wifi_pending=False,
            wifi_connected=True,
            ip="192.168.1.77",
            message="WiFi tested and saved",
        )
        expect(self.page.locator("#save-message")).to_contain_text("连接成功", timeout=6000)
        expect(self.page.locator("#saved-network")).to_contain_text("书房 2.4G")
        expect(self.page.locator("#connection-state")).to_contain_text("192.168.1.77")
        expect(self.page.locator("#portal-state")).to_contain_text("手动开启")
        expect(self.page.get_by_role("radio", name="书房 2.4G", exact=False)).to_be_checked()

    def test_reopened_page_can_finish_an_already_running_connection_test(self):
        # Break caught: a reloaded page treating another tab's active test as its unaccepted POST.
        self.api.status.update(
            result="testing", wifi_pending=True, message="Testing WiFi; old config kept"
        )
        self.ready()
        expect(self.page.locator("#save-message")).to_contain_text("正在测试")
        self.api.status.update(result="saved", wifi_pending=False, message="WiFi tested and saved")
        expect(self.page.locator("#save-message")).to_contain_text("连接成功", timeout=6000)
        expect(self.page.get_by_role("button", name="保存设置", exact=True)).to_be_enabled()

    def test_invalid_hidden_ssid_does_not_block_later_scanned_selection(self):
        # Break caught: an inactive manual field's byte-length validity blocking a scanned network.
        self.ready()
        self.page.get_by_role("radio", name="手动输入 / 隐藏网络").check()
        self.page.get_by_label("网络名称 (SSID)", exact=True).fill("中" * 20)
        self.select_study()
        self.save()
        self.assertEqual(self.api.posts[0]["wifi_ssid"], ["书房 2.4G"])

    def test_scan_error_notice_is_translated_and_retryable(self):
        # Break caught: exposing a known backend English notice without the Chinese recovery action.
        self.api.scan_states = ["error"]
        self.open()
        expect(self.page.locator("#scan-message")).to_contain_text("扫描失败")
        expect(self.page.locator("#scan-message")).to_contain_text("刷新")
        self.api.scan_states = ["ready"]
        self.page.get_by_role("button", name="刷新网络", exact=True).click()
        expect(self.page.get_by_role("radio", name="书房 2.4G", exact=False)).to_be_visible()

    def test_wifi_failure_reasons_give_specific_chinese_recovery_hints(self):
        # A timeout must identify the stage without diagnosing an incorrect password.
        self.ready()
        for message, hint in [
            ("WiFi authentication timed out; old config kept", "认证超时"),
            ("WiFi handshake timed out; old config kept", "握手超时"),
            ("WiFi authentication failed; old config kept", "认证失败"),
            ("WiFi not found; old config kept", "未找到"),
        ]:
            with self.subTest(message=message):
                self.api.status.update(result="failed", message=message)
                expect(self.page.locator("#save-message")).to_contain_text(hint, timeout=6000)
                expect(self.page.locator("#save-message")).to_contain_text("原有")
                expect(self.page.locator("#save-message")).not_to_contain_text("密码错误")

    def test_untrusted_ssid_and_status_message_are_literal_text(self):
        marker = "已核对客厅 &amp; 书房的网络状态"
        # The scan and status requests start independently when the page opens.
        self.api.status.update(result="error", message=marker)
        with self.page.expect_response("**/api/status", timeout=6000) as first_status:
            self.ready()
        expect(self.page.locator("#networks")).to_contain_text(ATTACK)
        self.assertEqual(self.page.locator("#networks img").count(), 0)
        self.assertEqual(first_status.value.json()["message"], marker)
        expect(self.page.locator("#save-message")).to_have_text(marker, timeout=6000)
        self.assertEqual(self.page.locator("#save-message img").count(), 0)
        self.assertIsNone(self.page.evaluate("window.ssidExecuted"))

    def test_scan_http_failure_still_allows_manual_connection_and_retry(self):
        # Break caught: failed scans blocking the usable manual fallback, or never retrying.
        self.api.scan_code = 503
        self.open()
        expect(self.page.locator("#scan-message")).to_contain_text("失败")
        self.page.get_by_role("radio", name="手动输入 / 隐藏网络").check()
        self.page.get_by_label("网络名称 (SSID)", exact=True).fill("手动备用")
        self.api.scan_code = 200
        self.api.scan_states = ["ready"]
        self.page.get_by_role("button", name="刷新网络", exact=True).click()
        expect(self.page.get_by_role("radio", name="书房 2.4G", exact=False)).to_be_visible()
        self.save()
        self.assertEqual(self.api.posts[0]["wifi_ssid"], ["手动备用"])

    def test_save_http_failure_is_visible_and_form_can_be_retried(self):
        # Break caught: swallowing validation/storage HTTP failures as accepted saves.
        self.ready()
        self.api.save_code = 500
        self.api.save_text = "Configuration write failed"
        self.select_study()
        self.page.get_by_role("button", name="保存设置", exact=True).click()
        expect(self.page.locator("#save-message")).to_contain_text("写入失败")
        expect(self.page.get_by_role("button", name="保存设置", exact=True)).to_be_enabled()
        expect(self.page.get_by_role("radio", name="书房 2.4G", exact=False)).to_be_checked()

    def test_status_http_failure_never_reports_success_and_recovers(self):
        # Break caught: treating unavailable verification as success or abandoning polling.
        self.ready()
        self.save()
        self.api.status_code = 503
        expect(self.page.locator("#save-message")).to_contain_text("无法", timeout=6000)
        expect(self.page.locator("#save-message")).not_to_contain_text("连接成功")
        self.api.status_code = 200
        self.api.status.update(result="saved", wifi_pending=False, message="Settings saved")
        expect(self.page.locator("#save-message")).to_contain_text("设置已保存", timeout=6000)

    def test_lost_post_response_reconciles_accepted_success_without_losing_draft(self):
        # Break caught: a transport failure permanently masking this request's actual result.
        self.ready()
        self.select_study()
        self.api.save_abort = True
        self.page.get_by_role("button", name="保存设置", exact=True).click()
        expect(self.page.get_by_role("button", name="保存设置", exact=True)).to_be_disabled()
        expect(self.page.locator("#save-message")).to_contain_text("正在测试", timeout=6000)
        self.assertTrue(self.api.posts[-1].get("request_id"))
        self.page.get_by_label("Wi-Fi 密码", exact=True).fill("still-editing")
        self.api.status.update(result="saved", wifi_pending=False, message="WiFi tested and saved")
        expect(self.page.locator("#save-message")).to_contain_text("连接成功", timeout=6000)
        expect(self.page.get_by_label("Wi-Fi 密码", exact=True)).to_have_value("still-editing")
        expect(self.page.get_by_role("button", name="保存设置", exact=True)).to_be_enabled()

    def test_lost_post_response_reconciles_terminal_failure_even_without_testing_poll(self):
        # Break caught: relying on seeing the transient testing phase rather than request identity.
        self.ready()
        self.select_study()
        self.api.save_abort = True
        self.page.get_by_role("button", name="保存设置", exact=True).click()
        self.api.status.update(
            result="failed",
            wifi_pending=False,
            message="WiFi authentication failed; old config kept",
        )
        expect(self.page.locator("#save-message")).to_contain_text("认证失败", timeout=6000)
        expect(self.page.get_by_role("button", name="保存设置", exact=True)).to_be_enabled()

    def test_unreceived_post_never_claims_unrelated_previous_saved_result(self):
        # Break caught: clearing transport errors by accepting a stale result from an older save.
        self.api.status.update(
            result="saved", request_id="previous-request", message="Settings saved"
        )
        self.ready()
        self.api.save_abort = True
        self.api.save_accept = False
        self.page.get_by_role("button", name="保存设置", exact=True).click()
        for _ in range(2):
            with self.page.expect_response("**/api/status", timeout=6000):
                pass
        expect(self.page.locator("#save-message")).not_to_contain_text("设置已保存")
        expect(self.page.get_by_role("button", name="保存设置", exact=True)).to_be_disabled()

    def test_config_http_failure_does_not_enable_a_dangerous_blind_save(self):
        # Break caught: submitting defaults before saved config was loaded.
        self.api.config_code = 503
        self.open()
        expect(self.page.locator("#save-message")).to_contain_text("读取")
        expect(self.page.get_by_role("button", name="保存设置", exact=True)).to_be_disabled()

    def test_empty_scan_can_use_manual_network_and_auto_portal_shows_remaining_time(self):
        # Break caught: an empty scan having no useful path forward; manual AP showing a timeout.
        self.api.networks = []
        self.api.scan_states = ["ready"]
        self.api.status.update(portal_persistent=False, seconds=142)
        self.open()
        expect(self.page.locator("#scan-message")).to_contain_text("未找到")
        expect(self.page.locator("#portal-state")).to_contain_text("142")
        self.page.get_by_role("radio", name="手动输入 / 隐藏网络").check()
        expect(self.page.get_by_label("网络名称 (SSID)", exact=True)).to_be_visible()

    def test_actual_page_mobile_and_desktop_screenshots(self):
        self.api.networks[-1] = {"ssid": "卧室路由器", "rssi": -73, "secure": True}
        self.api.config["mqtt_host"] = "192.168.1.27,broker.lan:1884"
        self.api.status.update(
            wifi_connected=True, mqtt_connected=True, mqtt_endpoint="broker.lan", mqtt_port=1884
        )
        self.ready()
        self.assertLessEqual(self.page.evaluate("document.documentElement.scrollWidth"), 360)
        self.page.screenshot(path=str(ARTIFACTS / "portal-mobile.png"), full_page=True)
        self.page.get_by_text("高级设置", exact=False).click()
        self.page.locator(".advanced").screenshot(path=str(ARTIFACTS / "portal-mqtt-mobile.png"))
        self.page.set_viewport_size({"width": 1280, "height": 1000})
        self.page.screenshot(path=str(ARTIFACTS / "portal-desktop.png"), full_page=True)


def main():
    global OPTIONS
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default=os.environ.get("CXX", "g++"))
    parser.add_argument("--browser-channel", choices=["chromium", "chrome", "msedge"])
    parser.add_argument("--test", help="Run one unittest method by name")
    OPTIONS = parser.parse_args()
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(PortalBrowserTests)
    if OPTIONS.test:
        suite = unittest.TestSuite([PortalBrowserTests(OPTIONS.test)])
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
