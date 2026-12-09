# Daikin ARC480A36: khôi phục hồ sơ NHA HOAN

## Nguyên nhân

Log web cổng 8000 cho thấy hai yêu cầu bật bị chặn trước khi phát IR vì hồ sơ được lưu dưới dạng RAW và chưa có cấu hình sóng mang. Remote vẫn điều khiển máy bình thường không có nghĩa mọi lần mắt thu KY-022 đều nhận đủ khung.

Trong sáu mẫu đã lưu, ba mẫu có đủ 319 khoảng xung và đúng checksum DAIKIN152: bật 27°C, bật 28°C, tắt 26°C. Ba mẫu còn lại bị cắt (207, 193, 243 khoảng). Các mẫu đầy đủ lệch thời gian so với cửa sổ mặc định của bộ giải mã. Trạng thái quạt giải mã thực tế là Medium; nhãn Auto do người dùng xác nhận trong chế độ RAW không được coi là bằng chứng giải mã.

## Thay đổi

- Giải mã bổ sung riêng cho DAIKIN152, kiểm tra đủ phần đầu, 152 bit, phần cuối, chữ ký và checksum. Giữ nguyên độ dung sai của bộ thu chung.
- Báo rõ khung Daikin thiếu dữ liệu để người dùng thu lại, không cho xác nhận mẫu thiếu này thành RAW.
- Khôi phục hồ sơ RAW chỉ khi có ít nhất hai mức nhiệt ON khác nhau và một khung OFF giải mã hợp lệ, khớp nhiệt độ/trạng thái đã gắn nhãn. Không suy đoán giao thức từ tên remote.
- Bản khôi phục giữ ba mẫu hợp lệ, bỏ ba mẫu bị cắt, dùng giao thức native DAIKIN152 và giữ các byte riêng của remote khi tạo lệnh nhiệt độ/quạt/OFF.
- Không gắn trạng thái đã kiểm chứng trên điều hòa cho các lệnh mới. Hồ sơ Funiki không thuộc thao tác khôi phục.
- Bổ sung tìm model ARC480A36, hướng dẫn bật bằng COOL hoặc ON/POWER và tắt bằng OFF riêng hoặc POWER tùy remote. Nút ON/OFF thuộc TIMER là hẹn giờ.

DAIKIN152 trong ứng dụng hiện hỗ trợ 18–30°C, quạt Auto/nhẹ/vừa/mạnh. Mức 17°C nằm ngoài giới hạn của giao thức này và sẽ được báo rõ. Nhiệt độ bắt đầu học vẫn chọn được, mặc định 26°C.

## Kiểm tra phần mềm

- 69 bài kiểm tra Python đạt.
- Kiểm tra trình duyệt luồng học trên máy tính/điện thoại đạt, dùng thiết bị mô phỏng.
- Kiểm tra lõi học/hồ sơ/bộ lập lệnh đạt.
- Dữ liệu xung thực: ba khung đầy đủ giải mã đúng; khung thiếu hoặc sửa sai checksum bị loại.
- Khôi phục thất bại nếu thiếu bằng chứng OFF hoặc thiếu hai mức ON hợp lệ.
- Tạo và giải mã lại 52 tổ hợp nhiệt độ/quạt (18–30°C × 4) cùng OFF, bảo toàn các byte riêng của ARC480A36.
- Kiểm tra hồi quy Funiki và 60 bộ mã trong danh mục đạt. Đây là kiểm tra phần mềm, không xác nhận điều hòa đã nhận IR.

Tài liệu chính hãng về cách bố trí nút ARC480A36: [Daikin EZi Series](https://www.daikin.com.sg/resources/ck/files/catalogue/EZi%20Series%20Brochure.pdf).

## Thử trên máy thật

Đã nạp qua COM9 thành công, kiểm tra hash dữ liệu flash đạt. Bảng phân vùng SHA-256 `B5F6CF62AC8CB0D6AA16C130B954CAA28896082330C27FA7D294B4ABA6F4F290` khớp bản trước; không xóa toàn bộ flash. Dịch vụ web cổng 8000 và 8001 đã khởi động lại, giữ cấu hình Wi-Fi/API key.

Đọc lại từ ESP32 sau khôi phục: slot 1 NHA HOAN, backend native, protocol_id 70 (DAIKIN152), evidence_source 3, generation 2, sample_count 3, baseline 26°C/quạt vừa, phạm vi 18–30°C, fan_mask 15, raw_needs_carrier false. Danh sách vẫn có slot 0 tên 12 và slot 1 tên NHA HOAN. Bộ đếm phát IR vẫn bằng 0; thao tác nạp/khôi phục/kiểm tra web không gửi lệnh điều khiển điều hòa.

Kiểm tra web thật ở hai kích thước 1440×1000 và 390×844 đạt: đang chọn NHA HOAN, đã kết nối, ẩn cấu hình RAW, không tràn ngang và không có lỗi JavaScript. Chỉ cho phép GET/HEAD trong lượt kiểm tra này. Bảy lệnh chat được phân tích và kiểm tra khả năng điều khiển mà không gửi xuống bo; 17°C được từ chối đúng với thông báo phạm vi 18–30°C.

Mở http://127.0.0.1:8000, Ctrl+F5, chọn NHA HOAN; hướng LED phát vào điều hòa. Có thể thử lần lượt “mở 26”, “chỉnh nhiệt độ 23”, “tắt điều hòa”. Mỗi lệnh gửi một lần, quan sát phản ứng máy trước lệnh tiếp theo. Trạng thái trên web là mục tiêu đã gửi, không phải cảm biến xác nhận trạng thái máy.

Chi tiết bản nạp, phân vùng và kết quả đọc lại thiết bị được lưu trong thư mục `D:\hoan datn\IR_Daikin_Review_20261108`.
