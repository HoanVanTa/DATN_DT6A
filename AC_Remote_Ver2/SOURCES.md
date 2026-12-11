# Nguồn mã và hồ sơ

## Nguồn chính

1. [IRremoteESP8266 2.9.0 — SupportedProtocols](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/SupportedProtocols.md): đối chiếu giao thức/model có trong thư viện; không bảo đảm mọi sản phẩm cùng hãng.
2. [CommonAcControl](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/examples/CommonAcControl/CommonAcControl.ino): API trạng thái chung IRac.
3. [FAQ chính thức](https://github.com/crankyoldgit/IRremoteESP8266/wiki/Frequently-Asked-Questions): trạng thái đầy đủ của điều hòa, UNKNOWN/RAW và hạn chế đo sóng mang bằng đầu thu giải điều chế.
4. [Tasmota IR](https://tasmota.github.io/docs/Tasmota-IR/): tham khảo IRHVAC và quản lý trạng thái, không chép firmware Tasmota.
5. [ToniA/arduino-heatpumpir](https://github.com/ToniA/arduino-heatpumpir): nguồn mở thay thế để đối chiếu danh mục. Chưa dùng mã từ kho này trong firmware hiện tại.

Link nguồn từng cấu hình có trong `CATALOG.md`. Tên model là gợi ý của mã nguồn; vẫn phải đọc model dàn lạnh/remote thật và kiểm tra thực tế.

## Bản thư viện được đóng kèm

`src/IRremoteESP8266` lấy từ `D:\Arduino_BT\libraries\IRremoteESP8266\src`, bản cài 2.9.0 tại máy làm việc. Bản cài này đã có sửa tương thích ESP32 core 3.x từ trước. Vì vậy không gọi thư mục đóng kèm là bản nguyên trạng của tag upstream.

Bản riêng giúp giữ thư viện toàn cục và sketch Funiki cũ nguyên vẹn. Những thay đổi bổ sung của SmartIR so với bản cài làm nguồn:

| Tệp | Thay đổi |
|---|---|
| `IRsend.h`, `IRsend.cpp` | Ghi đè tần số/duty có giới hạn và bù thời gian cho một phiên gửi; 0 giữ cấu hình giao thức; có hàm xóa ghi đè |
| `IRac.cpp` | Áp dụng Toshiba model A/B đã chọn trước khi gửi; giữ đúng giao thức 176 bit khi giải mã Haier; hook Toshiba chỉ dùng cho unit test |
| `ir_Toshiba.cpp` | `toCommon()` trả model từ nibble đã có thay vì luôn `-1` |

`vendor_manifest.json` ghi SHA-256 và tệp khác với bản cài nguồn. Không thay thế bản cài nguồn bằng thư mục này.

Danh mục chọn giá trị model hợp lệ cho các biến thể A/B của Haier176 và Hitachi AC1. Điều này tránh đưa giá trị `-1` (không biết model) vào enum encoder chỉ nhận A/B.

Giấy phép thư viện giữ tại `src/IRremoteESP8266/LICENSE.txt` ([LGPL 2.1](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/LICENSE.txt)); giữ các thông báo bản quyền trong nguồn. `tests/support/IRsend_test.h` cũng lấy từ bộ kiểm thử thư viện và giữ thông báo gốc. Khi phân phối firmware/sản phẩm, cần giữ nguồn/thay đổi và thực hiện nghĩa vụ của giấy phép tương ứng.

## Dữ liệu Funiki

`factory_funiki_raw.h` sao nguyên `captured_remote.h` của sketch Funiki cũ; `coolix_waveform.h` phát triển từ `measured_control.h`. Dữ liệu ON/OFF đã được thu từ remote người dùng, khác với cấu hình ứng viên chỉ lấy từ thư viện.

- ON gốc: COOLIX `0xB21FC8`, AUTO 25°C. OFF: `0xB27BE0`.
- Trạng thái COOL 25°C/26°C quạt AUTO đã giải mã được ở phiên trước; các mức khác và fan thấp/vừa/cao được sinh theo giao thức.
- Người dùng xác nhận tăng/giảm nhiệt độ đã hoạt động với sketch trước. Không gán xác nhận này cho từng nhiệt độ cụ thể; lưu riêng `prior_temperature_adjustment_confirmed`. Phiên bản đã nạp chính xác và fan chưa được xác nhận riêng. Hai mã 25/26 có log tại `D:\hoan datn\Funiki_Temp_Fan_20261103\indexed_observations.json`.
- Các cờ kiểm chứng nhập lại được ghi `verification_origin=2`, không gọi là thử thực tế mới của firmware đa hồ sơ.

Tần số 38 kHz/duty 33% là cấu hình phát đã sử dụng, không phải kết quả đo tần số quang của remote. Đấu dây, nguồn, công suất LED và khoảng cách ảnh hưởng độ tin cậy/xung thu; không chứng minh giao thức tự đổi theo mạch đấu.
