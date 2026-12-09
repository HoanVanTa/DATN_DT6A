# Chọn hãng/model và hướng dẫn khi mất remote — 06/11/2026

- Thay danh sách gợi ý lẫn hãng, ID giao thức và mã remote bằng danh sách hãng theo tên, có nhóm Hãng khác/Chưa biết hãng.
- Model là tùy chọn, thu gọn mặc định. Tìm theo mã trong đúng hãng, bỏ qua dấu phân cách và khác biệt chữ hoa/thường. Các bí danh cùng bộ mã nằm trong một lựa chọn.
- Không biết/không thấy model gửi lựa chọn toàn hãng (`brand:Daikin`), tránh việc tên `daikin` bị hiểu là một mẫu cụ thể.
- Hãng khác được gửi để firmware học tự nhận dạng khi có remote; Chưa biết hãng dùng `auto`. Không tạo ứng viên giả khi mất remote.
- Các mẫu chưa có encoder được ghi rõ Cần remote để học. Khi ESP trả `NO_CATALOG_CANDIDATE`, chat hướng dẫn chọn lại theo hãng, xem tem hoặc học từ remote tương thích.
- Nút nhập mẫu Funiki chỉ hiện khi chọn Funiki.

Kiểm tra đạt:

- 39 kiểm thử Python; `node --check web/app.js`.
- Các luồng trình duyệt `browser_onboarding.py`, `browser_multi.py`, `browser_remote_press.py`.
- `browser_catalog.py`: model cụ thể, toàn hãng, model không có, hãng khác/chưa biết hãng, đổi hãng xóa model cũ, model chưa có encoder, mất remote và lỗi không có ứng viên. Kiểm tra trên 1440×1000 và 390×844, không tràn ngang.
- Quan sát ảnh giao diện máy tính/điện thoại. Các API dùng ESP mô phỏng; chưa xác nhận khả năng nhận lệnh của máy điều hòa thật trong phiên sửa giao diện.

Để áp dụng lời hướng dẫn Python mới, chạy lại `python app.py --port 8000` rồi tải web bằng Ctrl+F5.
