# Gợi ý lệnh và nhiệt độ bắt đầu học

## Mốc học 26°C

Trong form Tạo hồ sơ, trường **Nhiệt độ bắt đầu học remote** mặc định 26°C. Có thể chọn từ 17 đến 28°C, với điều kiện máy hỗ trợ mức đó và hai bước tăng tiếp theo. Lựa chọn được nhớ trên trình duyệt.

Nếu chọn 26, chuỗi học là **26 → 27 → 28 → 27 → 26**, sau đó quạt tùy chọn và OFF. Chọn 27 thì chuỗi là 27 → 28 → 29 → 28 → 27. Hướng dẫn và kiểm tra trên ESP32 dùng cùng giá trị, kể cả mẫu RAW phải xác nhận bằng tay. Mẫu ON giải mã được nhưng sai mức bắt đầu sẽ bị từ chối.

Đây là điểm chuẩn để học, không giới hạn nhiệt độ điều khiển về sau. Hồ sơ native có thể tạo các mức mà giao thức/model hỗ trợ; RAW vẫn chỉ dùng tổ hợp đã học. Hồ sơ đã lưu giữ nguyên dữ liệu; thay mốc của hồ sơ mới không sửa âm thầm baseline của hồ sơ cũ.

Firmware bổ sung trường `learning_start_temperature` trong status và `start_temperature` cho yêu cầu `setup_start`. Web nhận biết bản cũ chưa hỗ trợ chọn mốc; không tự gán nhãn RAW 26°C cho một phiên firmware đang dùng 25°C. Bản mới mặc định 26°C cho cả thiết lập từ web và Serial. Không đổi schema lưu hồ sơ, khóa API hay bảng phân vùng.

## Câu rõ và câu cần lựa chọn

- **Chỉnh nhiệt độ 30** → mục tiêu 30°C.
- **Mở 21** → yêu cầu bật làm mát ở 21°C.
- **Chinh nhit do 24** → gợi ý nút **Đặt 24°C · bật làm mát**, chưa phát IR.
- **Nóng quá** → khi biết nhiệt độ đang yêu cầu, gợi ý giảm 1°C hoặc 2°C; người dùng chọn rồi mới gửi.
- Câu phủ định, điều kiện, hẹn giờ, nhiều mục tiêu hay số không hợp lệ không được biến thành một lệnh khẳng định.

Gợi ý chạy local bằng từ khóa và so sánh cách viết. Mỗi đề xuất được kiểm tra theo giới hạn hồ sơ, mức quạt, cấu hình RAW và tổ hợp đã học. Không gợi ý một tổ hợp RAW chưa có hoặc mức nhiệt ngoài giới hạn đã công bố của hồ sơ.

Mỗi nhóm lựa chọn có mã xác nhận, hết hạn sau 120 giây và chỉ dùng một lần. Chọn gợi ý từ một boot/hồ sơ khác bị từ chối. Nhấp lại hoặc gửi lại cùng mã tin nhắn không phát hai lần. Nếu phản hồi lệnh chưa rõ, chương trình không tự gửi lại.

## Liên hệ với đếm người

Chat biến câu nhập hoặc lựa chọn thành yêu cầu có cấu trúc, ví dụ `temperature=23`. Module đếm người sau này có thể tạo trực tiếp cùng loại yêu cầu. Cả hai phải qua lớp kiểm tra hồ sơ và bộ lập kế hoạch trên ESP32, rồi bộ phát theo giao thức hoặc RAW.

Do đó thuật toán đếm người không cần hiểu tiếng Việt. Phần điều phối Auto/Manual và quy tắc theo số người là bước triển khai riêng; các giới hạn hồ sơ và quy tắc bật/tắt tiếp tục được dùng chung.
