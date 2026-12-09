# Bước kế tiếp: Wi-Fi, chatbot và OLED

Tài liệu này lưu kế hoạch ban đầu. Bản hiện tại đã tích hợp điều khiển qua Wi-Fi và hiển thị trạng thái trên OLED. Xem [hướng dẫn đấu dây và kiểm tra](OLED_VA_LED_IR.md).

## Phần đã chuẩn bị

Các hàm `SmartIrApp::setupStart()`, `setupRemote()`, `cancelSetup()`, `execute()`, `lastUiEvent()` và `setUiSink()` là điểm nối cho giao diện. Sự kiện có mã, thông báo tiếng Việt, bước học, ô hồ sơ, nhiệt độ dự kiến và số thứ tự. Vòng lặp không chờ USB và không tự phát khi khởi động.

Đây là nền tảng tích hợp, không phải API HTTP đã chạy. Bản hiện tại trả `wifi_integrated=false`, `oled_integrated=false`.

## Chatbot hiện có đã đối chiếu

Chat “Tạo chat box điều khiển ESP32-S3”, dự án `D:\hoan datn\AC_Chat_Local` có `HttpDevice` trong `device.py`. Hiện client gọi:

- `GET /api/status`, kiểm `firmware`, `boot_id` và `state`.
- `POST /api/command`, gửi `action`, `value`, `request_id`, `boot_id`; kiểm lại ID và `ir_sent`.
- Bộ chuyển lệnh hiện có power, temperature và adjust_temperature. Fan và hướng dẫn nhiều hồ sơ cần bổ sung.
- Client hiện chỉ chấp nhận firmware `iot-ir-ac-hybrid-chat-1` hoặc `ac-chat-link-test-1`; không thể dùng nguyên với sketch này. Bản test link thành công trước đây chỉ chứng minh liên kết/GPIO, không chứng minh điều khiển điều hòa.

Giai đoạn này không sửa chatbot và không tuyên bố nó đã kết nối bản đa hồ sơ.

## Luồng giao diện đề xuất

1. Adapter cấp nguồn → OLED báo đang khởi động.
2. Nếu chưa có Wi-Fi: OLED chỉ tên mạng thiết lập, ứng dụng mở trang cấu hình; lưu mạng rồi kết nối.
3. Ứng dụng hỏi hãng, model dàn lạnh, mã remote/vị trí nếu biết. Lưu thông tin người dùng cùng hồ sơ.
4. Hỏi còn remote không. Có: hiện lần lượt cùng hướng dẫn COOL/AUTO, ON, nhiệt độ, quạt, OFF. Mất: lọc template phù hợp; mỗi phép thử hiện cấu hình và đợi người dùng yêu cầu phát, sau đó hỏi kết quả.
5. Hiện hồ sơ đã lưu và chức năng nào đã học/kiểm chứng. Chọn máy rồi mở chat điều khiển.
6. Chat hiểu “tăng 1 độ máy phòng ngủ”, chuyển thành lệnh có slot và action. ESP kiểm hồ sơ, giới hạn và trạng thái trước khi phát. Giao diện hiển thị “đã gửi IR”; chỉ báo máy nhận khi có nguồn xác nhận phù hợp.

## Phần cần triển khai khi nối chatbot

- Wi-Fi provisioning không chặn vòng lặp học; không ghi cứng mật khẩu vào sketch. OLED hiển thị trạng thái từ cùng event/capability.
- Hợp đồng `/api/status` cho firmware mới và danh sách năng lực. `state` phải phân biệt mục tiêu, trạng thái chưa biết và phản hồi máy thật.
- HTTP `/api/command` gọi cùng `execute()` qua hàng đợi trên vòng lặp; thêm fan và chọn hồ sơ. Giữ `boot_id`, `request_id`, chống phát lặp khi mạng timeout; không tự retry mù một lệnh IR.
- API thiết lập/học/tìm và luồng sự kiện; không ép app suy đoán bước từ chuỗi Serial.
- Cập nhật client whitelist theo firmware/capability mới; chỉ bỏ giới hạn học cũ khi endpoint mới thực sự hoạt động.
- Bảo vệ API nội bộ bằng cơ chế khóa đang có, giới hạn độ dài/loại giá trị và số yêu cầu.
- Tách từ ngữ chatbot khỏi dữ liệu sóng: AI chỉ chọn hành động có cấu trúc; firmware sở hữu template, xung, kiểm tra và điều phối.

## OLED

“OLED 0.96 inch” chưa xác định được driver/chân. Cần xác nhận module dùng SSD1306 hay SH1106, I2C hay SPI, độ phân giải, địa chỉ và dây SDA/SCL thực tế trước khi gán chân. Không tự mặc định chân gây trùng với RX4/TX5.

UI nên hiện một bước ngắn mỗi màn hình, ví dụ “Chọn máy trên app”, “COOL / AUTO / 25°C”, “Bấm ON”, “Tăng lên 26°C”, “Máy đã bật chưa?”. App chứa phần giải thích dài; OLED hiển thị chỉ dẫn đang cần làm. Font tiếng Việt và dung lượng thư viện sẽ được chọn khi biết đúng module.
