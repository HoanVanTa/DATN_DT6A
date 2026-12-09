# AC Chat Local — dùng firmware hybrid đang hoạt động

Chatbot đã được chỉnh để dùng đúng firmware của bạn:
`D:\datn\SmartIR_ESP32S3_Firmware-main\iot_ir_ac_hybrid`.

[Giao diện hybrid (mô phỏng)](docs/chat-hybrid-preview.jpg) · [Kết quả kiểm tra](docs/KIEM_TRA.md)

**Không nạp bản độc lập `firmware/AC_Chat_S3` của lần thử trước.** Dùng profile,
mã remote, GPIO và bảng phân vùng của bản hybrid đã chạy được.

Đã bổ sung [bản sửa trạng thái pair và quyền nhận IR](docs/SUA_LOI_PAIR.md).
Lệnh Serial mới: `cancel` để thoát phiên pair/learn đang chờ mà không xóa profile.

## Những thay đổi

- Thêm `ac_chat_api.cpp/.h`, `ac_chat_config.example.h`, file key riêng `ac_chat_config.h`.
- Thêm khởi tạo/poll HTTP trong `iot_ir_ac_hybrid.ino`, cùng tùy chọn Wi-Fi local.
- HTTP gọi đúng `acHybridDriver.sendPower(...)` và `applyClimate(...)` như Serial cũ.
- Bản HTTP ban đầu giữ nguyên 26 file gốc ngoài sketch. Bản sửa pairing sau đó
  cập nhật thêm ac_onboarding.h và tách enum/kiểm tra trạng thái sang ac_onboard_phase.h.
  Hàm phát IR, GPIO, profile/raw store, định dạng NVS và bảng phân vùng giữ nguyên.
- Chatbot trên máy tính nhận firmware ID `iot-ir-ac-hybrid-chat-1`; dùng profile
  trên bo và không gửi lệnh pair/học lại qua HTTP.

Bản sao trước khi sửa nằm ở:
`D:\hoan datn\AC_Chat_Local\backups\hybrid_before_http_3de102ff`.
Thư mục `build_artifacts` giữ binary/config của bản build cũ trên máy tính;
đây không phải bản sao flash/NVS đã đọc từ bo.

## Chạy trên máy tính

Mở **http://127.0.0.1:8000**. Máy chủ chạy nền, mặc định **MÔ PHỎNG**.
Chạy lại bằng `CHAY_CHATBOT.cmd` hoặc `python app.py` trong thư mục này.
Python 3.10+, không cần pip/API AI. Đây là chatbot hiểu lệnh theo quy tắc,
chưa phải hội thoại AI tự do.

Lệnh: `bật điều hòa`, `tắt điều hòa`, `đặt 26 độ`, `tăng 1 độ`, `giảm 2 độ`,
`trạng thái`, `trợ giúp`. Nhận cả không dấu. Một câu một lệnh, nhiệt độ nguyên
16–30°C, mỗi lần tăng/giảm 1–5°C. Bật dùng power ON của profile cũ, không tự ép 26°C.

## Nạp bản hybrid có HTTP

1. Mở đúng `iot_ir_ac_hybrid.ino` trong đường dẫn firmware gốc ở trên.
2. Dùng lại board, flash, PSRAM và **Partition Scheme của bản đã chạy**.
   **Giữ Erase All Flash Disabled** để không xóa NVS/profile/mã remote.
   Không dùng partitions.csv của bản độc lập cũ.
3. Giữ `WIFI_SSID`/`WIFI_PASS` thật trong config.h. Nếu còn giá trị mẫu thì điền
   thông số của bản bạn đã nạp; không chia sẻ mật khẩu.
4. Giữ các thư viện của bản hybrid: dtg, IRremoteESP8266. Lớp HTTP dùng thêm
   ArduinoJson 7.4.3, WebServer/WiFi của ESP32 core; máy tính này đã có chúng.
5. `ac_chat_config.h` đã chứa key riêng, cùng key đã lưu cho chatbot ở
   `data/config.json`. Không cần chép key bằng tay, không đưa hai file này lên repo/báo cáo.
6. Build/Upload, Serial Monitor **115200 baud**. Đọc dòng:
   `[CHAT] API: http://<IP-thực-tế>:8080`.
7. Trong chatbot mở **Kết nối thiết bị**, chọn **ESP32-S3 thật**, nhập địa chỉ có
   `:8080`. Để trống key để giữ khóa đã lưu. Bấm **Lưu và kiểm tra kết nối**.
8. Nếu bo đã có profile hoạt động, dùng ngay. **Không cần pair/học lại** chỉ vì
   thêm chatbot. Khi cần mã RAW mới, vẫn dùng Serial `learn cool_26`; pairing
   vẫn dùng `pair` theo quy trình cũ.

Chưa tự nạp bo trong phiên này. Giữ nguyên sơ đồ GPIO4/5/6/7/8 của bạn.
ESP32 dùng Wi-Fi 2.4 GHz; máy tính dùng Wi-Fi/Ethernet cùng LAN.

## Chế độ local / DTG

File `ac_chat_config.h` riêng hiện đặt `AC_CHAT_LOCAL_ONLY=1`: dùng Wi-Fi từ
config.h, bỏ qua dtg.begin/run để không chờ cloud. IR/pairing vẫn như cũ;
điều khiển local không cần Internet. Đổi thành 0 nếu muốn giữ DTG Wi-Fi/MQTT
và thêm HTTP; khi đó DTG có thể làm HTTP chậm lúc mất kết nối cloud.
File example mặc định 0 để giữ hành vi DTG khi chưa có cấu hình riêng.

## Xác nhận lệnh và giới hạn

“Đã phát IR” nghĩa là driver trả thành công, chưa chứng minh điều hòa phản hồi.
Nhiệt độ trên web là trạng thái yêu cầu, không phải số đo nhiệt độ phòng.
Profile/trạng thái lưu từ lần trước có thể khác máy thực tế sau mất điện.

Với RAW, thiếu cool_XX sẽ bị API từ chối trước khi phát. Không báo mã ON dự phòng
là đã đặt đúng nhiệt độ. Sau power ON, API tạm bỏ mốc nhiệt độ vì mã ON có thể
mang nhiệt độ khác; đặt nhiệt độ tuyệt đối trước khi tăng/giảm.
Đang học/pair qua Serial sẽ chặn lệnh chat. Không tự gửi lại lệnh khi timeout.

Luồng: trình duyệt → Python localhost:8000 → HTTP Wi-Fi :8080 → ac_chat_api →
AcHybridDriver cũ → IR. API: GET /api/status và POST /api/command, header X-AC-Key.
Action: power boolean, temperature 16–30, adjust_temperature −5…−1/1…5.
POST cần request_id và boot_id lấy từ status. Kết quả sent/partial có ir_sent;
partial có thể đã phát nhưng chưa xác nhận đúng nhiệt độ, không tự retry.

Bo giữ 8 kết quả gần nhất chống trùng trong cùng boot; máy tính giữ 128 tin nhắn.
Nhật ký 200 lệnh trong RAM, xuất JSON trước khi dừng. Dùng trên LAN tin cậy,
không mở cổng điều khiển ra Internet. Dừng tiến trình nền đúng ứng dụng bằng:
`& 'D:\hoan datn\AC_Chat_Local\DUNG_CHATBOT.ps1'` trong PowerShell.

Kiểm tra: `python -X utf8 -m unittest discover -s tests -v`, `node --check web/app.js`.
[Kết quả hiện tại](docs/KIEM_TRA.md). Kết quả/ảnh của bản độc lập trước nằm trong
docs/*STANDALONE_V1*, không phải xác nhận bản hybrid đã chạy trên bo.
