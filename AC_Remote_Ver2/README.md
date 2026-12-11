# AC_Remote_Ver2

ESP32-S3 tham gia Wi-Fi 2,4 GHz đã cấu hình và cung cấp API ở cổng 8080 cho AC_Chat_Local. Bo đọc cảm biến, đếm người, chạy AUTO và phát hồng ngoại theo hồ sơ điều hòa. Web Smart Room chạy trên máy tính.

1. Mở **AC_Remote_Ver2.ino** bằng Arduino IDE. Cấu hình Wi-Fi và API key trong `chat_wifi_private.h`. Nếu chưa có file, sao chép `chat_wifi.example.h`. Dùng ESP32-S3, Flash 4 MB, **No OTA / 2 MB APP / FFat** và **Erase All Flash Disabled**. [Hướng dẫn nạp](NAP_ARDUINO.md)
2. Chạy [CHAY_CHATBOT.cmd](../AC_Chat_Local/CHAY_CHATBOT.cmd). Trên máy tính mở [127.0.0.1:8000](http://127.0.0.1:8000/). Trên điện thoại cùng Wi-Fi, mở địa chỉ HTTPS cổng 8002 in trong cửa sổ chạy web. Đăng nhập bằng tài khoản web trên máy tính. [Hướng dẫn mở từ điện thoại](../AC_Chat_Local/docs/KET_NOI_DIEN_THOAI_VA_WIFI.md)
3. Nếu web chưa kết nối bo, xem địa chỉ ESP32 trên OLED hoặc dòng `[CHAT]` trong Serial Monitor. Vào **Thiết lập kết nối**, chọn thiết bị thật và điền địa chỉ đó kèm `:8080`. Dùng lại API key đã lưu nếu trùng với khóa trong firmware.

**Lịch sử hoạt động** ở cột phải ghi lệnh tay, AUTO và kết quả phát IR. ESP32 lưu tối đa 256 sự kiện. Giờ được đồng bộ từ máy chủ Python khi đọc trạng thái của bo sau mỗi lần khởi động.

---

# SmartIR Multi-AC v3.0

Hai SR05 ở cửa (A ngoài, B trong) và LD2410C trên UART1 GPIO1 gửi dữ liệu qua Wi-Fi
đến mục **Đếm người** của web AC Chat. ESP32-S3 có thể chạy bằng adapter 5 V.
Xem [cách nạp firmware và cấp nguồn](NAP_ARDUINO.md) trước khi dùng.

[Đấu dây hai SR05 và dùng AUTO](AUTO_SR05.md). A → B tính vào, B → A tính ra. Mở Đếm người để lấy nền và xác nhận số người ban đầu. ESP32-S3 tiếp tục đếm và chạy AUTO khi đóng web.

Firmware ESP32-S3 quản lý nhiều hồ sơ điều hòa. AC Chat gọi firmware qua Wi-Fi để điều khiển, chọn hồ sơ, học remote và thử bộ mã. Xem mục cấu hình Wi-Fi trong `NAP_ARDUINO.md` và hướng dẫn tại `AC_Chat_Local/README.md`. Xem [đấu dây OLED và LED báo IR](OLED_VA_LED_IR.md) để lắp màn hình, LED và cảm biến nhiệt độ/độ ẩm tùy chọn.

## Bắt đầu

1. Đọc `NAP_ARDUINO.md`, mở `SmartIR_Multi_AC.ino` và tự nạp bằng Arduino IDE.
2. Mở Serial Monitor, 115200 baud, Newline. Gõ `status`.
3. Nếu báo `STORAGE_NEEDS_INIT`, dùng `storage init CONFIRM` để khởi tạo phân vùng FFat. Lệnh có thể xóa dữ liệu FFat khi phân vùng chưa mở được.
4. Chọn hãng/model trước bằng `catalog`, rồi `setup start` và trả lời còn/mất remote. Xem từng bước trong `HUONG_DAN_NGUOI_DUNG.md`.

Để dùng lại mẫu Funiki đã thu trong phiên trước:

```text
profile import-funiki 0
status
```

Lệnh nhập không phát IR. Sau đó tự thử `power on`, `temp 25`, `temp +`, `temp -`, `fan auto`, `power off` **từng lệnh một** và quan sát máy giữa các lần gửi.

## Đã có

- 8 ô hồ sơ độc lập, chọn lại hồ sơ đã lưu sau khởi động.
- 62 mục giao thức/model dựa trên IRremoteESP8266 2.9.0; 60 có encoder chung để thử khi mất remote. Đây là danh mục ứng viên chưa kiểm chứng trên từng máy thật. Xem `CATALOG.md` và `catalog.json`.
- Có remote: học ON → tăng hai lần → giảm hai lần → chọn học quạt hoặc bỏ qua → OFF. Lưu cả xung thực nhận và trạng thái giải mã.
- Học máy thuộc hãng khác hoặc chưa biết hãng bằng cùng quy trình; xem `HOC_MAU_NHIEU_HANG.md` để phân biệt bộ mã, mẫu RAW và tần số sóng mang.
- Mất remote: lọc theo hãng, mã model có trong bảng hoặc ID mẫu; thử ON từng cấu hình, chờ người dùng báo có/không, dừng và lưu khi được xác nhận.
- Điều khiển bật/tắt, nhiệt độ tuyệt đối/tăng/giảm, quạt AUTO/thấp/vừa/cao. Khoảng mặc định 17–30°C; một số mẫu giới hạn từ 18°C theo encoder.
- Tách dữ liệu đã học, dữ liệu sinh theo giao thức và chức năng đã được người dùng xác nhận trên máy thật.
- Hai bản ghi/ô, CRC và số thế hệ để quay về bản hợp lệ khi lần ghi mới chưa hoàn tất.
- Mẫu Funiki gốc được mang sang bằng lệnh nhập riêng; thư mục `Funiki_IR_Learn_Replay` đang dùng được giữ nguyên.

## Hiểu đúng việc “học tần số”

KY-022 xuất chuỗi bao xung sau giải điều chế. Dữ liệu đang thu không cho biết chính xác sóng mang của remote là bao nhiêu Hz. Hồ sơ nhận dạng giao thức/trạng thái từ xung; sóng mang dùng cấu hình của giao thức hoặc giá trị thử có ghi rõ nguồn. Trường `carrier_measured` luôn là `false`.

Khi mất remote, thuật toán tìm **bộ giao thức + model + cấu hình sóng mang** có thể điều khiển máy. ESP không tự nghe tiếng bíp hoặc tự biết cánh gió đã mở. Mỗi phép thử cần người dùng trả lời; không chạy quét liên tục.

## Tài liệu và mã chính

| Tệp | Nội dung |
|---|---|
| `HUONG_DAN_NGUOI_DUNG.md` | Quy trình còn/mất remote, điều khiển và xử lý lỗi |
| `HOC_MAU_NHIEU_HANG.md` | Học chung cho nhiều hãng, cách xử lý RAW và ý nghĩa tần số IR |
| `NAP_ARDUINO.md` | Cài đặt bo, bộ nhớ, Serial và tự nạp |
| `CATALOG.md` | Mã chọn hãng/model và nguồn từng cấu hình |
| `ARCHITECTURE.md` | Luồng học, bộ lập lệnh, lưu hồ sơ và ý nghĩa kiểm chứng |
| `NEXT_CHATBOT_OLED.md` | Điểm nối với chatbot cũ và kế hoạch OLED/Wi-Fi |
| `SOURCES.md` | Nguồn GitHub, giấy phép, thay đổi thư viện riêng |
| `VALIDATION.md` | Kiểm thử phần mềm và giới hạn thử thực tế |
| `smartir_app.cpp` | Lớp ứng dụng và các lệnh Serial |
| `learning_wizard.cpp`, `discovery.cpp` | Hai nhánh thiết lập |
| `ir_adapter.cpp`, `command_planner.cpp` | Thu/phát và kiểm tra lệnh |

Sau khi nạp và kết nối Wi-Fi, cấp nguồn cho bo bằng adapter và thao tác trên web AC Chat. Các lệnh Serial vẫn có thể dùng để kiểm tra và chẩn đoán.
