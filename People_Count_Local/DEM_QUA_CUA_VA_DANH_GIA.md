# Đếm qua cửa trước khi dùng tự động điều hòa

## Thiết lập trên web

1. Sau khi cập nhật mã Python, dừng máy chủ cũ bằng Ctrl+C trong terminal đã chạy nó. Chạy lại `CHAY_CHATBOT.cmd` trong thư mục `AC_Chat_Local`. Không cần nạp lại ESP32 cho bản thay đổi này.
2. Mở `http://127.0.0.1:8000/#people`, Ctrl+F5. Dùng **Xem vùng quét 8×8** để xem khoảng cách đo được ngay cả trước khi lấy nền. **Cửa phòng 3D → Mô phỏng** minh họa các tình huống vào, ra và quay đầu.
3. Cố định cảm biến ở cửa. Với vị trí trên đỉnh cửa, hướng mặt đo xuống giữa lối đi để người đi ngang qua cả hai phía vùng quét. Để cửa ở vị trí sẽ dùng, đưa người và vật di chuyển ra khỏi vùng nhìn rồi xác nhận và bấm **Lấy nền trống**. Quá trình lấy 45 khung mất khoảng 9 giây ở 5 Hz.
4. Bấm **Bắt đầu đi thử**, rồi trong vòng 30 giây cho một người đi chậm từ ngoài vào trong và đi hẳn ra khỏi vùng quét. Nếu thấy **Dùng chiều vừa đo**, bấm để áp dụng. Web lưu chiều vừa đo trong trình duyệt. Khi khởi động lại ở cùng vị trí và góc lắp, lấy nền rồi bấm **Vị trí giữ nguyên · Dùng chiều đã lưu**. Khi đổi vị trí hoặc góc, lấy nền và đi thử lại.
5. Đợi vùng cửa trống, nhập số người thực tế trong phòng và bấm **Xác nhận số ban đầu**. Thử từng người một theo cả hai chiều. Nếu lượt đi thử bị từ chối nhiều lần, xem lưới 8×8 để kiểm tra người có đi qua cả hai phía hay chỉ lướt qua mép vùng quét.

Mỗi `#ID` là một cụm hình học được theo dõi tạm thời. Một người quay lại sau khi ra khỏi vùng nhìn có thể được cấp ID khác. Thiết bị không nhận diện tên, mặt hay danh tính. Tránh để hai người che nhau ở giai đoạn thử đầu; kết quả đếm không được xem là kiểm định thực tế cho cửa khác.

Cảnh 3D ánh xạ hàng/cột đo lên lối đi minh họa, không phải bản dựng kích thước hay dáng người thật. Hình mờ là vị trí dự đoán. Chữ **đã vào/đã ra** đến từ sự kiện đã xác nhận của bộ đếm, không lấy từ hoạt ảnh.

## Cách thuật toán hoạt động

- ESP32-S3 đã dùng FreeRTOS: tác vụ riêng đọc ToF và tạo khung 8×8, vòng lặp chính lo IR/Wi-Fi và gửi dữ liệu qua USB. Tách tác vụ giúp việc đọc cảm biến và điều khiển cùng chạy; nó không giải quyết lỗi phân cụm hay che khuất.
- Python lấy nền, lọc ô hợp lệ, gom cụm theo vị trí/độ sâu bằng DBSCAN, rồi dùng Kalman và gán cụm để nối các điểm đo qua nhiều khung. Khi người đổi hướng, vị trí đo gần nhất giúp giữ mã theo dõi nếu dự đoán vận tốc cũ lệch.
- Đếm khi cùng quỹ đạo có ít nhất hai điểm đo xác nhận một phía, một điểm đo ở vùng cửa, và hai điểm đo xác nhận phía đối diện. Đi vào rồi quay về cùng phía không đổi số. Điểm chỉ dự đoán không xác nhận được lượt.
- Nếu mất dấu giữa cửa, nhiều cụm nhập nhau, thiếu khung hoặc nhận lượt ra khi bộ đếm bằng 0, hiển thị cần đối chiếu lại. Khi chỉ đang chờ xác nhận lượt, số trong phòng có thể vẫn hiện mốc gần nhất, nhưng điều hòa tự động chờ tới khi lượt ổn định.
- Số cụm trong vùng nhìn khác với số trong phòng. Số trong phòng bằng số ban đầu + lượt vào − lượt ra, và chỉ dùng khi bộ đếm còn hợp lệ. Một cảm biến 8×8 ở 5 Hz có thể bỏ sót người đi nhanh hoặc che nhau; cần thử trên đúng cách lắp.

## Thử và đánh giá theo từng giai đoạn

1. **Đếm ổn định:** giữ cấu hình cố định, ghi lượt thực và lượt hệ thống theo thời điểm, kể cả lượt bị bỏ hoặc trùng. Thử riêng một người, quay đầu, đứng giữa cửa, đi nhanh và hai người nối đuôi. Đo tỷ lệ lượt đúng chiều, lượt bỏ sót/lượt đếm nhầm, sai số số người trong phòng và số lần phải xác nhận lại.
2. **Điều khiển:** sau khi lượt thực đạt yêu cầu, kiểm tra ở chế độ mô phỏng điều hòa trước. Khi đếm hợp lệ, chính sách mặc định là 1–2 người → 27°C; 3–4 → 26°C; từ 5 → 25°C. Chờ ổn định trước khi phát; người dùng phải chủ động bật tự động. Giá trị nhiệt độ là setpoint yêu cầu, không phải phép đo nhiệt độ phòng.
3. **Lịch sử tự động:** trong mục **Tự động theo số người**, web hiển thị 30 mốc gần nhất theo giờ Việt Nam. **Tải CSV** xuất toàn bộ mốc đã lưu, gồm thay đổi số người và tổng lượt vào/ra, lý do tạm chờ, mức nhiệt trước và mức yêu cầu, thời gian ổn định đến lúc thử gửi lệnh, cùng kết quả mô phỏng hoặc phát IR. Dữ liệu lưu trong `AC_Chat_Local/data/automation_history.sqlite3` và đọc lại được sau khi khởi động web. Chế độ ghi trong cột `mode`.
4. **Đánh giá tự chỉnh:** đối chiếu thời gian trong CSV với số kWh của điều hòa trong các phiên có thời lượng, điều kiện và tải người tương đương. Đo riêng một phiên đặt nhiệt cố định và một phiên tự động. Lịch sử hỗ trợ đối chiếu số lần chỉnh, thời gian chờ và các khoảng mất dữ liệu. Tính phần trăm tiết kiệm bằng `(kWh cố định − kWh tự động) / kWh cố định × 100` khi mức cố định lớn hơn 0.
