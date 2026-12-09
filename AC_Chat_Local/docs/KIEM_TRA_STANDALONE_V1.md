# Kết quả kiểm tra — 28/10/2026

- Python 3.14.8: 16 bài unittest đạt, gồm xử lý tiếng Việt, câu phủ định/không rõ,
  giới hạn nhiệt độ, mốc chưa biết, học mô phỏng, cấu hình, chống thực hiện lặp,
  HTTP qua thiết bị giả lập, sai key, reboot, mất phản hồi và không tự retry.
- JavaScript: `node --check web/app.js` đạt. Giao diện chạy thực trên trình duyệt:
  nhập “Đặt điều hòa 26 độ”, bấm giảm 1 độ, học mã 26°C mô phỏng, mở thiết lập
  kết nối thật; nhiệt độ yêu cầu cập nhật 26 → 25°C. Không có lỗi/warning JavaScript.
- Arduino CLI, core ESP32 3.3.12, target ESP32-S3, flash 16 MB: build hoàn tất,
  mã chương trình 937.577 byte, RAM tĩnh 47.536 byte. ArduinoJson 7.4.3,
  IRremoteESP8266 2.9.0 RAW subset kèm trong sketch. Bảng phân vùng riêng:
  NVS 256 KB tại 0x310000, app tại 0x10000, phù hợp flash tối thiểu 4 MB.
- Kiểm tra nhị phân bảng phân vùng so với `flash_args`: địa chỉ nạp app khớp
  0x10000, NVS 256 KB, không chồng lấn và nằm trong 4 MB flash. Script
  `tests/check_firmware.py` đạt. Cú pháp PowerShell của script dừng máy chủ đạt.
- Máy chủ local trả HTTP 200 tại http://127.0.0.1:8000, đang chạy nền.
- Ảnh `chat-preview.jpg` là dữ liệu mô phỏng, không phải phản hồi từ điều hòa thật.

Chưa nạp bo, chưa thử Wi-Fi/IR hoặc xác nhận tương thích remote trên phần cứng thật.
File cấu hình mẫu chưa có SSID/mật khẩu/key thật. Phải điền `config.h` và build/nạp
lại để sử dụng thực. Chưa kiểm tra build bằng PlatformIO hoặc board có cấu hình khác.
Số RAM trên chỉ là số tĩnh do linker báo, chưa bao gồm các buffer IR/Wi-Fi cấp phát
trong lúc chạy. Build thành công không chứng minh máy điều hòa đã nhận được mã IR.
