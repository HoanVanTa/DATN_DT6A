# Kiểm tra web có tiếng bíp nhưng Daikin chưa bật

## Dữ liệu của lượt báo lỗi

Web cổng 8000 ghi nhận học đủ sáu bước lúc 21:02–21:03 và hai lệnh bật lúc 21:03:58, 21:04:15. API ESP32 xác nhận đã gọi hàm gửi, route `daikin152_template`. Người dùng xác nhận web làm máy bíp nhưng cánh gió vẫn đóng, quạt không chạy; nút COOL trên remote gốc bật được máy và đã dùng OFF để tắt lại.

Hồ sơ mới tên `Nha Hoan`, slot 1, generation 1, native DAIKIN152, sáu mẫu đầy đủ 319 khoảng xung, checksum hợp lệ. ON 26°C/AUTO có payload `11DA270000313400A0000000000000C50008E4`; OFF có payload `11DA270000303400A0000000000000C5400823`.

Đã đối chiếu bằng kiểm thử: encoder cũ tạo đúng 19 byte ON giống mẫu đã học. Không có bằng chứng lệnh ON bị chuyển thành OFF trong dữ liệu. Khác biệt quan sát được là khoảng nghỉ bit 1: mẫu ON có trung vị 1.298 µs (các mẫu còn lại khoảng 1.281–1.304 µs), còn [thư viện DAIKIN152 v2.9.0](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Daikin.h) dùng 1.529 µs. Chưa thể khẳng định khác biệt này là nguyên nhân duy nhất trước khi thử vật lý bản sửa.

Tần số/duty bằng 0 trong metadata native biểu thị dùng cấu hình mặc định của giao thức, không phải bằng chứng sóng mang phát bằng 0 Hz.

## Đường phát mới

- Với DAIKIN152 có mẫu đủ khung và checksum hợp lệ, lấy thời gian leader/header/mark/footer từ mẫu đã học.
- Mệnh lệnh có payload giống mẫu ON/OFF thì giữ nguyên từng khoảng xung của mẫu.
- Khi đổi nhiệt độ/quạt, tiếp tục tạo dữ liệu và checksum bằng encoder native, giữ byte riêng của remote. Chỉ đổi khoảng space ở những bit thay đổi; dùng trung vị khoảng zero/one của mẫu phù hợp.
- Cấu hình sóng mang lấy theo native DAIKIN152 (38 kHz, duty mặc định 50%) khi hồ sơ không ghi đè. Đây là cấu hình giao thức, không phải đo sóng mang bằng KY-022.
- Không có mẫu đo hợp lệ thì giữ đường native encoder thông thường; không sử dụng khung thiếu/sai checksum làm nguồn thời gian.
- Route chẩn đoán mới: `daikin152_learned_on`, `daikin152_learned_off`, `daikin152_measured_generated`; số khoảng xung và cấu hình sóng mang được báo cụ thể.
- Không đổi schema, tên, generation hay dữ liệu hồ sơ. Giữ phần cảm biến/đếm người được tích hợp ở chat khác.

## Kiểm tra phần mềm đã đạt

- Fixture ON/OFF thực lấy từ hồ sơ mới, đối chiếu hash `B76441EB` và `01D6AC8B`.
- Payload ON trước khi sửa giống hệt mẫu; timing đường thư viện khác dữ liệu đo.
- Đường replay mới giữ nguyên toàn bộ 319 khoảng ON và OFF khi đúng cấu hình đã học.
- 52 tổ hợp 18–30°C ×4 nhóm quạt được tạo từ timing mẫu, kiểm tra checksum/trạng thái và giải mã lại qua đường mặc định hoặc fallback DAIKIN152 giống firmware thực.
- Giữ byte model riêng, hỗ trợ bộ đệm nguồn/đích trùng nhau, từ chối mẫu thiếu.
- Kiểm thử lõi học/hồ sơ, hồi quy Funiki và 60 bộ mã trong danh mục đạt.

Lượt kiểm tra Serial chỉ đọc/xuất hồ sơ; tạm nhả COM9 từ dịch vụ đếm người rồi đã kết nối lại.

Máy tính khởi động lại lúc 21:30:55 trước khi bản biên dịch đầu hoàn tất; chưa nạp firmware ở mốc đó. Đã khôi phục web 8000 và dịch vụ đếm người 8766, chạy lại bản biên dịch.

Hồ sơ hiện tại sau khởi động lại tên `Hoan`, slot 1 generation 1, cũng có sáu khung checksum hợp lệ với cùng payload ON/OFF. Đã sao lưu lại toàn bộ trước nạp; hash ON `33EEF44D`, OFF `A83CEACB`, trung vị space bit 1 ở ON 1.261 µs. Đã thêm bộ fixture thứ hai và chạy lại kiểm thử: cả hai lượt thu đều replay nguyên khoảng xung và tạo/giải mã lại đủ 52 tổ hợp. Không gán hash của bộ mẫu cũ cho hồ sơ mới.

## Triển khai đã xác nhận

- Biên dịch firmware có cả phần ToF: flash 1.319.197 byte / 2.097.152 byte; biến toàn cục 150.448 byte / 327.680 byte RAM.
- Nạp thành công qua COM9 lúc 21:48, xác minh hash flash, không xóa toàn bộ flash. Bảng phân vùng giữ nguyên từng byte so với bản trước.
- SHA-256 tệp firmware: `acefbc13f68fea83431fc9d30e67d97f06e89a04e3c4e3cdc16166497eb43155`.
- Sau nạp, xuất lại hồ sơ slot 1 qua Serial và so sánh toàn bộ metadata cùng sáu mẫu: giống bản sao trước nạp. Hai hồ sơ `12` và `Hoan` vẫn cùng slot/generation.
- Web 8000 online, chọn `Hoan`; dịch vụ đếm người đã kết nối lại COM9. Boot ID `13c437ee1e26fb9f`; chưa phát thử IR tự động, tx sequence 0.
- Đang chờ người dùng kiểm tra một lần ON trên máy thật. Kiểm thử phần mềm và xác nhận gọi hàm phát không chứng minh điều hòa đã thực hiện lệnh.

Bằng chứng triển khai: `deployment_verification.json`, `profile1_after_upload.json`, `status_after_upload.json`, `upload.log` trong thư mục dưới đây.

Bằng chứng và bản sao mã trước sửa: `D:\hoan datn\IR_Web_Control_Check_20261108`.
