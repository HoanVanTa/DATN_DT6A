# Demo Smart Room

Bản demo chạy trên máy tính bằng Python 3.10 trở lên, không cần cài thêm thư viện. Dữ liệu của cảm biến A/B, radar và trạng thái điều hòa đều được mô phỏng.

1. Giải nén toàn bộ gói. Trong thư mục `AC_Chat_Local`, mở `CHAY_DEMO.cmd` trên Windows. Web sẽ mở tại `http://127.0.0.1:8003`.
2. Bấm **Tạo hồ sơ**, chọn hãng và đặt tên điều hòa. Chọn **Có**, rồi bấm **Remote đã sẵn sàng**.
3. Ở mỗi bước, chọn **Bấm remote** để tạo mẫu, rồi chọn **Đã bấm nút** để xác nhận. Chuỗi học gồm bật, tăng hai lần, giảm hai lần, quạt tùy chọn và tắt. Mẫu tắt hoàn tất lưu hồ sơ trong phiên xem trước.
4. Chọn **Bắt đầu điều khiển**, rồi bấm **Phát thử bật máy**. Chat sẽ hiện **Phát thử thành công trên web** khi cập nhật trạng thái. Bạn cũng có thể đặt nhiệt độ qua chat hoặc bật AUTO rồi sang tab **Đếm người**. Kịch bản Đếm người có thể chạy trước khi học remote.
5. Thử **Tạm ngắt dữ liệu** rồi **Khôi phục dữ liệu** trong tab **Đếm người**. Có thể xem giám sát ở tab **Điều khiển điều hòa** và tải CSV từ **Lịch sử tự động**.

Để chạy kịch bản đếm tự động, nhập `2` vào ô **Số người ban đầu** rồi bấm **Lấy nền trống**. Sau khi lấy nền, ô **Một người vào** sáng và bộ đếm tăng từ 2 lên 3. Sau 60 giây, ô **Một người ra** sáng và bộ đếm về 2. Lịch sử kết thúc với 1 lượt vào và 1 lượt ra.

Bạn cũng có thể nhập `đặt 26 độ`, `quạt vừa` hoặc `phòng có bao nhiêu người?` trong khung chat. Điều khiển tay sẽ tắt AUTO. Mỗi lần chạy lại, bản xem trước bắt đầu với 0 người và chưa có hồ sơ.

Nếu cần đổi cổng, chạy `python app.py --demo --port 8004 --open-browser` từ thư mục `AC_Chat_Local`.
