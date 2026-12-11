# Smart Room trên Vercel

Web từ xa hiển thị số người, radar, nhiệt độ cài đặt và trạng thái yêu cầu bật/tắt. Quyền điều khiển cho phép gửi lệnh bật, tắt, đặt nhiệt độ và đặt quạt cho hồ sơ điều hòa đang chọn trên ESP32. Kết quả xác nhận trên web là xác nhận phát IR từ ESP32. Trang localhost tiếp tục phục vụ chatbot, học remote, chọn hồ sơ và cài đặt cảm biến.

## Triển khai

1. Import repo GitHub vào một dự án Vercel riêng. Đặt **Root Directory** thành `SmartRoom_Cloud` và nhánh Production thành nhánh chứa thư mục này.
2. Gắn **Upstash Redis** vào dự án trong Vercel Marketplace. Dùng cơ sở dữ liệu riêng cho một thiết bị. Biến kết nối `KV_REST_API_URL` và `KV_REST_API_TOKEN` do tích hợp đặt tự động. Có thể cấu hình trực tiếp `UPSTASH_REDIS_REST_URL` và `UPSTASH_REDIS_REST_TOKEN` nếu đã có cơ sở dữ liệu.
3. Thêm biến môi trường Production trong Vercel. Đặt mật khẩu riêng tối thiểu 16 ký tự cho `SMARTROOM_OPERATOR_PASSWORD` và, nếu chia sẻ quyền chỉ xem, `SMARTROOM_VIEWER_PASSWORD`. Tạo hai chuỗi ngẫu nhiên riêng tối thiểu 32 ký tự cho `SMARTROOM_DEVICE_KEY` và `SMARTROOM_SESSION_KEY`. Ví dụ, chạy `node -e "console.log(require('node:crypto').randomBytes(32).toString('hex'))"` cho mỗi khóa. Redeploy sau khi lưu.
4. Sau buổi demo localhost, trong thư mục `SmartIR_Multi_AC`, sao chép `cloud.example.h` thành `cloud_private.h`. Đặt `SMARTIR_CLOUD_URL` thành link Production dạng `https://ten-du-an.vercel.app/api/device` và `SMARTIR_CLOUD_KEY` trùng với biến `SMARTROOM_DEVICE_KEY` trên Vercel. Tệp này được bỏ qua trong Git. Kiểm tra lại cấu hình Wi-Fi và thay thông tin cũ trong `chat_wifi_private.h` nếu chúng từng được đưa lên GitHub. GitHub lưu các phiên bản cũ của tệp.
5. Nạp firmware theo [hướng dẫn ESP32-S3](../SmartIR_Multi_AC/NAP_ARDUINO.md), dùng bảng phân vùng hiện tại và `EraseFlash=none` để giữ hồ sơ. ESP32 cần Wi-Fi có Internet và đồng bộ được giờ NTP để xác thực HTTPS.
6. Mở URL Production trên điện thoại dùng 4G. Đăng nhập bằng quyền **Chỉ xem** và kiểm tra số người. Đăng nhập bằng quyền **Điều khiển**, đặt nhiệt độ rồi đối chiếu xác nhận phát IR và phản ứng thực tế của điều hòa.

Máy tính chỉ cần lúc thiết lập hoặc để dùng các chức năng localhost. Sau khi ESP32 chạy độc lập, web Vercel đọc số liệu từ lần ESP32 gửi gần nhất. ESP32 kiểm tra lệnh định kỳ khoảng 12 giây. Lệnh hết hạn sau 50 giây và hệ thống không tự gửi lại lệnh đã được ESP32 lấy.

## Kiểm thử cục bộ

Chạy `node --test` trong thư mục này để kiểm tra API với ESP32 và kho dữ liệu mô phỏng. Biên dịch firmware có cấu hình cloud bằng `NAP_FIRMWARE.ps1 -CompileOnly` để kiểm tra mã ESP32 trước khi nạp.
