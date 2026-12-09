# Ghép VL53L8CX vào web AC Chat

Để dùng firmware hiện tại với nguồn riêng, xem [đếm trên ESP32-S3 qua Wi-Fi](CHAT_VA_TU_DONG_THEO_SO_NGUOI.md). Nội dung bên dưới ghi lại bản thử USB tháng 11.

Mở `http://127.0.0.1:8000/#people`. Web có hai mục **Điều khiển điều hòa** và
**Đếm người · VL53L8CX**, dùng cùng ESP32-S3.

## Kết nối

- Điều khiển điều hòa: web → Python → Wi-Fi → ESP32 → IR, RX GPIO4 / TX GPIO5.
- Cảm biến: VL53L8CX → I²C SDA GPIO8 / SCL GPIO9 → cùng ESP32 → USB COM →
  `People_Count_Local` → bản đồ và kết quả trên web.
- GND chung, nguồn cảm biến theo đúng breakout đã dùng trong bản thử cũ.
  Không đưa điện áp 5 V vào GPIO của ESP32.

Đây là bản ghép chạy thuật toán trên máy tính. Cần giữ USB với máy tính và
máy chủ Python đang chạy. Nếu mở web trên điện thoại, cổng COM được chọn
vẫn là cổng của máy tính làm máy chủ, không phải cổng trên điện thoại.

## Dùng

1. Nạp `SmartIR_Multi_AC/SmartIR_Multi_AC.ino` mới, giữ bảng phân vùng 4 MB
   `noota_ffat`, USB Hardware CDC + CDC On Boot, Erase All Flash Disabled.
   Cần thư viện `STM32duino VL53L8CX` đã dùng cho bản thử cảm biến.
   Không nạp firmware sensor-only vào bo đang dùng để điều khiển IR.
2. Chạy web như trước: `python app.py --port 8000` trong `AC_Chat_Local`.
   Nếu web đang chạy thì chỉ tải lại trang bằng Ctrl+F5.
3. Chọn **Đếm người**, chọn COM của cùng ESP32 (hiện là COM9), bấm **Kết nối**.
   Đóng Serial Monitor trước vì một cổng COM chỉ được một chương trình mở.
4. Chờ bản đồ 8×8 cập nhật. Giữ cảm biến cố định, để trống vùng nhìn, đánh dấu
   xác nhận rồi bấm **Lấy nền**; chờ khoảng 9 giây.
5. Thử một người và kiểm tra A/B như bản cũ. Đổi sang mục Điều khiển điều hòa
   để dùng IR; việc nhận dữ liệu vẫn tiếp tục khi đổi mục hoặc đóng trình duyệt.

`app.py` chạy trực tiếp `PeopleApp` và `EdgeEngine` từ `People_Count_Local`, cùng
máy chủ HTTP với chatbot. API cảm biến là `/api/people/*`; các URL `/people/api/*`
cũ vẫn dùng chung dữ liệu. Khi dừng web, chương trình đóng cả cổng COM và luồng
đọc cảm biến. Nền trong RAM cần lấy lại sau khi khởi động lại chương trình.

`CHAY_CHATBOT.cmd` dùng môi trường `People_Count_Local/.venv` đã có thư viện.
Nếu cài trên máy mới, cài các gói trong `AC_Chat_Local/requirements.txt` vào môi
trường Python trước khi chạy. Điện thoại dùng cùng web và mật khẩu LAN như phần
điều khiển; các thao tác cảm biến dùng cùng phiên và kiểm tra Origin.

Lần chuyển từ bản trước, dừng cả phiên AC Chat cũ và phiên `people_server.py`
cổng 8766, rồi chạy lại **CHAY_CHATBOT.cmd**. Bản thống nhất phục vụ ở cổng 8000.

## Phạm vi kết quả

Thuật toán DBSCAN + Kalman và chẩn đoán A/B giữ nguyên từ dự án đếm trước.
Con số trên web là **số cụm ứng viên trong vùng nhìn**, chưa phải số người của
cả phòng. Giao diện chưa cộng/trừ lượt vào/ra và chưa tự chỉnh điều hòa theo
số người. Mất dữ liệu hiển thị chưa rõ, không suy thành 0 người.

Firmware đọc cảm biến trong tác vụ riêng trên core 0, dùng bộ đệm cố định và
gửi tối đa 5 khung/giây. Chỉ luồng chính viết các khung JSON lên USB để tránh
trộn với nhật ký IR. Dữ liệu cảm biến tạm dừng khi thiết lập/học remote. Lỗi
cảm biến không chặn việc khởi động web và ứng dụng IR.

Không tự lấy nền khi mở web hoặc sau khi nạp firmware; phải xác nhận cảnh trống.
Thử thực tế số người và khả năng học/phát IR đồng thời vẫn cần đối chiếu với
người/máy điều hòa thật.

## Kết quả trên bo ngày 08/11/2026

- Đã nạp riêng chương trình tại `0x10000`; esptool xác minh hash đạt.
- Firmware: 1.318.185 byte mã; biến toàn cục 150.448 byte. Đây là số liệu
  build, chưa phải số RAM còn trống khi tất cả chức năng chạy đồng thời.
- Bảng phân vùng build khớp từng byte với bảng đang có trên bo. Đã sao lưu
  FFat và vùng bảng phân vùng/NVS trước khi nạp; không format bộ nhớ.
- Web cổng 8000 kết nối được ESP32; hồ sơ `12`, slot 0, generation 1 giữ nguyên.
- Dịch vụ cảm biến mở được COM9 và nhận đúng trạng thái `smartir-tof-s3-1`.
  Người dùng xác nhận **chưa nối cảm biến**, phù hợp với trạng thái
  `sensor_not_found_check_SDA8_SCL9`; chưa nhận khung khoảng cách.
- Kiểm tra web máy tính/điện thoại đạt, không có lỗi JavaScript. 75 kiểm thử
  AC cũ, 4 kiểm thử tích hợp mới, 9 kiểm thử thuật toán và 8 kiểm thử A/B đạt.
- Chưa lấy nền, thử đếm người hay phát IR để kiểm tra đồng thời trên phần cứng.

Nhật ký và kết quả kiểm tra lưu trong `IR_People_Web_Review_20261108`.
