"""Natural requests stay distinct from questions, reports and denied actions."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from commands import Command, CommandError, parse


class NaturalRequestTests(unittest.TestCase):
    def test_requested_target_and_direct_address(self):
        for text in (
            "cho tôi về nhiệt độ 22", "cho toi ve nhiet do 22",
            "bạn chỉnh về 22 nhé", "ban chinh ve 22 nhe",
            "bạn hãy chỉnh về 22 độ", "bạn ơi, cho tôi về 22 độ",
            "tôi muốn điều hòa về 22 độ", "toi muon dieu hoa ve 22 do",
            "mình muốn máy lạnh xuống nhiệt độ 22", "em cần máy về hai mươi hai độ",
            "toi bảo cho tôi về nhiệt độ 22", "toi bao cho toi ve nhiet do 22",
            "tôi bảo bạn chỉnh về 22 độ", "tôi yêu cầu bạn đặt 22 độ",
        ):
            with self.subTest(text=text):
                self.assertEqual(parse(text), Command("temperature", 22))

    def test_direct_address_keeps_relative_and_power_commands(self):
        for text, command in (
            ("bạn giảm 2 độ nhé", Command("adjust_temperature", -2)),
            ("bạn tăng 1 độ", Command("adjust_temperature", 1)),
            ("bạn tắt điều hòa", Command("power", False)),
            ("tôi yêu cầu bạn bật máy lạnh", Command("power", True)),
        ):
            with self.subTest(text=text):
                self.assertEqual(parse(text), command)

    def test_added_prefixes_do_not_authorize_questions_or_denials(self):
        for text in (
            "bạn có thể chỉnh về 22 không", "bạn chỉnh về 22 được không",
            "bạn đừng chỉnh về 22", "bạn không được đặt 22",
            "tôi bảo bạn đừng đặt 22", "tôi yêu cầu bạn không bật điều hòa",
            "tôi bảo nếu nóng thì chỉnh 22", "bạn chỉnh 22 khi có người",
            "tôi bảo bạn đặt 22 hay 26", "bạn chỉnh về 22 rồi tắt",
            "tôi bảo bạn đặt -22", "bạn đặt 22.5 độ", "bạn đặt 31 độ",
            "điều hòa đang ở 22 độ", "tôi muốn điều hòa ở 22 độ",
            "tôi nói điều hòa đang ở 22 độ", "tôi bảo bạn rằng đặt 22 độ",
        ):
            with self.subTest(text=text), self.assertRaises(CommandError):
                parse(text)


if __name__ == "__main__":
    unittest.main()
