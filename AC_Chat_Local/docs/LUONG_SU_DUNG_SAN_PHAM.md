# Luồng dùng sản phẩm không cần công cụ lập trình

## Trạng thái hiện tại

Đây là định hướng phát triển, chưa phải tính năng đã triển khai.

- Firmware đang nhận tên Wi-Fi, mật khẩu và khóa điều khiển từ `SmartIR_Multi_AC/chat_wifi_private.h` lúc biên dịch.
- Giao diện đang được Python phục vụ trên máy tính, gọi HTTP đến IP ESP32 và dùng khóa đã lưu trong `data/config.json`.
- Khách dùng sản phẩm hoàn chỉnh cần thực hiện các bước thiết lập qua giao diện, thay vì sửa file, chạy Python hoặc nạp firmware.

## Trải nghiệm cần có

1. Bên làm sản phẩm nạp sẵn firmware, kiểm tra phần cứng và cấp định danh/mã ghép nối riêng cho mỗi thiết bị trước khi giao.
2. Khách cấp nguồn. Nếu chưa có Wi-Fi, thiết bị chuyển sang chế độ thiết lập và có đèn báo rõ.
3. Khách dùng điện thoại kết nối thiết bị, mở hướng dẫn bằng mã QR, chọn Wi-Fi nhà mình và nhập mật khẩu.
4. Thiết bị báo kết nối thành công. Người dùng mở giao diện điều khiển do thiết bị phục vụ và ghép nối bằng mã riêng; không cần biết địa chỉ IP dạng số.
5. Sau khi ghép nối, ứng dụng lưu thông tin xác thực và tự dùng lại. Người dùng chọn hồ sơ, học remote hoặc thử mã rồi điều khiển.
6. Khi đổi router/mật khẩu, người dùng đưa thiết bị về chế độ cài mạng qua thao tác vật lý được hướng dẫn trên vỏ. Thao tác cài lại mạng giữ dữ liệu hồ sơ điều hòa.

## Bổ sung theo ACWebRemote và OLED, 2026-11-08

Người dùng chỉ cần hộp thiết bị đã nạp sẵn, nguồn điện và điện thoại. Web chat, trang cài đặt và API phải được phục vụ trực tiếp từ ESP32; luồng Python trên máy tính hiện tại là bản phát triển. Chỉ thêm OLED hoặc trang cài Wi-Fi chưa đủ để bỏ phụ thuộc máy tính.

Đã đối chiếu [ACWebRemote](https://github.com/Alexeyisme/ACWebRemote) và [main.cpp hiện tại](https://github.com/Alexeyisme/ACWebRemote/blob/main/src/main.cpp): dự án dùng WiFiManager cho trang cài mạng, WebServer cho web trên bo và mDNS cho tên miền nội bộ. Đây là tham khảo cho lớp kết nối/giao diện. Phần học, hồ sơ đa giao thức và đường phát IR của dự án mình tiếp tục dùng logic đã kiểm tra, không thay toàn bộ firmware bằng mã tham khảo.

Luồng đề xuất (chưa triển khai):

| Giai đoạn | OLED hiển thị | Người dùng thao tác trên điện thoại |
|---|---|---|
| Bật lần đầu/chưa có mạng | Tên mạng riêng của hộp, chỉ dẫn mở trang thiết lập | Quét QR trên nhãn hoặc vào Wi-Fi chọn mạng của hộp |
| Cài mạng | “Cài Wi-Fi trên điện thoại”, địa chỉ thiết lập | Mở trang cài đặt, chọn Wi-Fi nhà từ danh sách, nhập mật khẩu và bấm Kết nối |
| Đang thử kết nối | Trạng thái kết nối hoặc mật khẩu chưa đúng | Sửa và thử lại nếu thất bại; không phải nạp code |
| Kết nối xong | Tên mạng, IP hiện tại và tên truy cập web | Kết nối lại Wi-Fi nhà rồi mở web chat của hộp |
| Dùng hằng ngày | Hồ sơ đang chọn, bước học hoặc mục tiêu nhiệt độ/quạt | Tạo/xóa/chọn hồ sơ, học remote, chat điều khiển |
| Đổi Wi-Fi | Chế độ cài mạng sau thao tác SETUP được hướng dẫn | Chọn mạng mới, giữ các hồ sơ điều hòa đã lưu |

Tên mạng như `AC-SETUP-A1B2`, địa chỉ thiết lập `192.168.4.1` và tên web như `acchat-a1b2.local` là ví dụ thiết kế. Mỗi hộp cần định danh và thông tin ghép nối riêng. mDNS là đường truy cập tiện lợi; OLED vẫn hiện IP hiện tại để dự phòng khi điện thoại/router không phân giải được tên. Có thể thiết kế thêm chế độ điều khiển trực tiếp qua mạng của hộp khi không có router.

OLED thông thường chỉ làm màn hiển thị. Việc chọn mạng và nhập mật khẩu diễn ra trên điện thoại; không cần nhập mật khẩu bằng nút nhấn trên OLED. QR kết nối ban đầu có thể in rõ trên nhãn vỏ thay vì phụ thuộc khả năng quét mã rất nhỏ trên OLED.

Tài liệu linh kiện đã có OLED I²C 0,96 inch 128×64. Bản bố trí V3 dùng SDA41/SCL42, thay phương án cũ 17/18. Đây là phương án dây trong tài liệu, cần đối chiếu dây thực tế trước triển khai. Driver SSD1306 hay SH1106 chưa xác nhận. Chưa thêm driver hoặc gán chân OLED trong firmware đang chạy.

Để giữ giao diện chat hiện tại, cần chuyển các phần còn phụ thuộc Python (hiểu câu lệnh, hội thoại hướng dẫn, xác thực phiên và phục vụ tài nguyên web) sang firmware và/hoặc JavaScript chạy trên trình duyệt. ESP32 tiếp tục kiểm tra lệnh, hồ sơ, khả năng điều khiển và chống gửi lặp trước khi phát IR. Bộ hiểu lệnh theo quy tắc hiện tại không cần một API AI bên ngoài để xử lý các câu điều khiển được hỗ trợ.

## Khóa điều khiển

- Mỗi thiết bị có khóa ngẫu nhiên riêng, được thiết bị/ứng dụng quản lý. Khách không tự nghĩ, sửa mã nguồn hoặc sao chép khóa dài.
- Mã ghép nối in trên nhãn/QR là thông tin để xác nhận quyền sở hữu trong phiên thiết lập; không dùng một khóa chung cho mọi sản phẩm.
- Việc trao đổi/lưu quyền điều khiển diễn ra sau khi xác thực phiên ghép nối. Không công khai khóa qua API đọc trạng thái hoặc trang giới thiệu chưa xác thực.
- Thiết lập lại quyền sở hữu là thao tác riêng với cửa sổ ghép nối có xác nhận vật lý. Không tự mất quyền điều khiển khi tải lại trang hay mất điện thông thường.

## Việc cần triển khai

- Firmware: lưu cấu hình mạng khi chạy, chế độ thiết lập Wi-Fi, ghép nối có xác thực, định danh thiết bị và quản lý khóa riêng.
- Firmware/web: phục vụ giao diện trên thiết bị và nhận diện đường truy cập thân thiện; bỏ phụ thuộc Python ở phía khách.
- Giao diện: kết nối lần đầu, ghép nối, đổi mạng và trạng thái lỗi theo ngôn ngữ người dùng.
- Kiểm tra trên phần cứng: chưa có mạng, nhập sai mật khẩu, đổi router, mất điện, mất phản hồi sau lệnh và ghép nối lại. Chỉ tự thử lại các thao tác đọc; lệnh có thể đã phát IR phải chờ xác nhận trạng thái.

Espressif có cơ chế nhận cấu hình Wi-Fi qua SoftAP/BLE và phiên có xác thực, có thể dùng làm nền cho phần thiết lập. Luồng sản phẩm và việc quản lý khóa phía trên là thiết kế của dự án, cần triển khai thêm: [Wi-Fi Provisioning cho ESP32-S3](https://docs.espressif.com/projects/esp-idf/en/v5.2/esp32s3/api-reference/provisioning/wifi_provisioning.html).
