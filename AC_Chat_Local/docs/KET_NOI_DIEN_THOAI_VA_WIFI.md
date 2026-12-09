# Kết nối điện thoại và đổi Wi-Fi

## Kết nối ESP32 vào Wi-Fi

ESP32 lấy tên và mật khẩu Wi-Fi từ `AC_Remote_Ver2/chat_wifi_private.h`. Khi chuyển mạng, cập nhật file đó và nạp lại với cùng bảng phân vùng và `EraseFlash=none` để giữ hồ sơ. Máy tính kết nối API của ESP32 qua Wi-Fi. Điện thoại truy cập máy chủ web trên máy tính.

## Mở web trên điện thoại

1. Chạy **CHAY_CHATBOT.cmd** hoặc **CHAY.cmd**. Máy tính mở [Smart Room localhost](http://127.0.0.1:8000). Nếu chưa có tài khoản quản trị, tạo tại địa chỉ localhost.
2. Kết nối điện thoại vào cùng Wi-Fi rồi mở địa chỉ HTTPS ở cổng 8002 được in ra. Cả hai máy dùng chung tài khoản và trạng thái Smart Room.
3. Lần đầu dùng chứng chỉ tự tạo, chuyển tệp công khai **data/tls/SmartRoom-CA.cer** sang điện thoại và cài làm CA tin cậy theo hướng dẫn của thiết bị. Kiểm tra tên **Smart Room LAN CA** trước khi cài. Dùng lại CA đó khi IP máy tính đổi. Lần đầu tạo chứng chỉ hoặc khi cần cấp lại chứng chỉ cần PowerShell 7.
4. Đăng nhập hoặc chọn **Tạo tài khoản** để tự đăng ký quyền xem. Quản trị viên cấp quyền điều khiển trong mục **Tài khoản**. Máy tính cần tiếp tục chạy **CHAY.cmd**. Nhấn Ctrl+C để dừng cả hai địa chỉ.

Nếu đã có chứng chỉ được tin cậy, đặt PEM có IP máy tính trong Subject Alternative Name vào **data/tls/cert.pem** và khóa riêng vào **data/tls/key.pem**. Khi có cặp tệp này, **CHAY.cmd** dùng chứng chỉ đã cấp.

File mở web dùng Python runtime thực và quy tắc tường lửa `SmartIR-Phone-Web-8002`: chỉ TCP 8002, chương trình Python đó, các địa chỉ máy tính thuộc mạng riêng và máy truy cập thuộc mạng cục bộ. Giữ nguyên các quy tắc khác. Lần đầu hoặc khi đổi bản Python, chạy CHAY.cmd bằng quyền quản trị để tạo hoặc cập nhật quy tắc. [Tài liệu Microsoft về quy tắc giới hạn theo chương trình/cổng/mạng](https://learn.microsoft.com/en-us/powershell/module/netsecurity/new-netfirewallrule?view=windowsdefender).

## Nếu chưa mở được

- Điện thoại phải dùng địa chỉ IP máy tính in ra trong cửa sổ, không dùng 127.0.0.1/localhost.
- Kiểm tra cửa sổ web còn chạy. Khi đóng cửa sổ hoặc máy tính ngủ, web không còn phục vụ.
- Nếu trang không tải: kiểm tra cùng mạng, không dùng mạng khách/cô lập thiết bị, nhập **https://** và đúng cổng 8002; có thể thử tắt VPN trên điện thoại.
- Nếu trình duyệt báo lỗi chứng chỉ, kiểm tra độ tin cậy và địa chỉ IP trong chứng chỉ.
- Nếu trang tải nhưng báo mất ESP32: kiểm tra nguồn bo và IP ESP32. Vào Kết nối thiết bị để cập nhật IP/cổng 8080 nếu router cấp địa chỉ mới; API key đã lưu có thể giữ nguyên. Đây là lỗi kết nối máy tính–ESP32, khác với kết nối điện thoại–máy tính.

Kiểm tra từ máy tính chỉ xác nhận được dịch vụ web, xác thực và cấu hình mạng. Đường truyền thật từ điện thoại cần được thử trên điện thoại.
