# Học remote mới và xóa hồ sơ

## Lỗi Daikin mới ghi nhận

Log lần học sau bản sửa RAW cho thấy đầu thu đã nhận đủ 319 khoảng xung, wire_protocol 70 (DAIKIN152), 152 bit, semantic true, nhưng bị từ chối với `wrong_fan`. Luồng học cũ bắt buộc AUTO ở lần bật đầu tiên; remote ARC480A36 gửi mức quạt vừa. Đây là lỗi điều kiện chấp nhận của luồng học, khác với lỗi thiếu mẫu hoặc thiếu sóng mang RAW trước đó.

Luồng mới nhận mức quạt thực tế của khung ON đầu tiên (Auto/thấp/vừa/cao), lưu làm mốc và yêu cầu giữ mức đó trong các bước nhiệt độ. Các bước học quạt riêng vẫn kiểm tra đúng mức đang yêu cầu. Sai nhiệt độ, nguồn, chế độ, giao thức, dữ liệu thiếu hoặc checksum sai vẫn bị từ chối. Không tự gán mọi xung thành mã hợp lệ.

Web hiển thị trạng thái vừa giải mã, ví dụ “BẬT, COOL, 26°C, quạt VỪA”, và dùng đúng mức quạt này trong hướng dẫn tăng/giảm. Khung nhận dạng là đầu Daikin nhưng bị thiếu hoặc lỗi dữ liệu không còn được đề nghị xác nhận RAW. Với giao thức chưa giải mã được, xác nhận RAW nêu rõ trạng thái cần đối chiếu và giới hạn chỉ phát lại các tổ hợp đã học.

## Xóa NHA HOAN rồi học lại

1. Mở http://127.0.0.1:8000, Ctrl+F5.
2. Nếu đang học dở, chọn **Dừng thiết lập**.
3. Chọn **Bắt đầu điều khiển**, chọn **NHA HOAN**, bấm **Xóa hồ sơ này**, đọc tên rồi xác nhận **Xóa hồ sơ**. Cũng có nút xóa tại mục **Hồ sơ điều hòa** ở cạnh phải hoặc phía dưới trên điện thoại.
4. Chọn **Tạo hồ sơ**, chọn ô trống, hãng Daikin; có thể tìm ARC480A36 hoặc bỏ qua model. Đặt tên, chọn nhiệt độ bắt đầu 26°C, chọn Có remote.
5. Chuẩn bị COOL/26°C, chọn Auto nếu có; bot sẽ đọc mức quạt thực tế ở lần bật. Tắt bằng OFF. Khi web chờ ON, hướng remote vào KY-022 khoảng 0,5–1 m, bấm COOL một lần. Không dùng nút ON/OFF thuộc TIMER.
6. Làm theo đúng chuỗi 26 → 27 → 28 → 27 → 26°C trên web; giữ nguyên mức quạt đã đọc. Nếu thu lại, đưa remote về mức trước theo hướng dẫn, không tăng tiếp sang nhiệt độ khác.
7. Học quạt nếu muốn, rồi bấm OFF riêng khi được yêu cầu để hoàn tất lưu hồ sơ.

Đối với remote khác, bot dùng giao thức giải mã được và giới hạn riêng của hồ sơ. Một số giao thức cần trạng thái nguồn trước đó. Nếu thư viện chưa hỗ trợ, vài mẫu RAW không đủ để suy ra mọi mức nhiệt độ/quạt; cần bổ sung bộ giải mã/bộ mã phù hợp để điều khiển tùy ý.

## Kiểm tra và triển khai

- 75 bài kiểm tra Python đạt; kiểm tra lõi học/hồ sơ đạt.
- Học mới với các khung Daikin thực đã lưu (27/28°C và OFF) cùng một khung 29°C tạo bằng phần mềm đạt, mốc quạt vừa, không dùng thao tác khôi phục hồ sơ.
- Học mới qua encode/decode với quạt cố định thấp/vừa/cao đạt trên DAIKIN152, COOLIX, DAIKIN, Panasonic, Gree, Toshiba và LG.
- Kiểm tra hồi quy 60 bộ mã, 52 tổ hợp Daikin và Funiki đạt.
- Kiểm tra trình duyệt mô phỏng trên máy tính/điện thoại đạt: hủy xóa không gửi lệnh; thông tin hồ sơ thay đổi thì từ chối; bấm hai lần chỉ xóa một lần; hồ sơ khác còn nguyên; hiển thị đúng quạt vừa.
- Firmware đã nạp COM9, hash flash đã kiểm chứng, bảng phân vùng giữ nguyên. Web cổng 8000/8001 đã cập nhật.
- Đọc lại thiết bị sau nạp: hồ sơ 12 generation 1 và NHA HOAN generation 2 vẫn còn; phiên học cũ đã kết thúc sau khởi động lại. Bộ đếm phát IR bằng 0 trong lượt kiểm tra của tác nhân.
- Đã mở và hủy hộp xác nhận xóa trên web thật bằng trình duyệt chỉ cho GET/HEAD, hai kích thước 1440×1000 và 390×844, không có lỗi JavaScript.

Chưa xác nhận trọn chu trình bằng lần bấm remote thật sau bản cập nhật này. Người dùng thực hiện lượt học mới để kiểm chứng phần cứng và thao tác thực tế. Dữ liệu kiểm tra nằm ở `D:\hoan datn\IR_Learn_Fresh_Review_20261108`.
