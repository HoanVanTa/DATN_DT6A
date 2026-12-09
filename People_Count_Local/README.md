# Thử đếm người bằng VL53L8CX và ESP32-S3

Đây là bản thử VL53L8CX qua USB. Firmware chính SmartIR Multi-AC hiện dùng [hai SR05 ở A và B](../SmartIR_Multi_AC/AUTO_SR05.md); web AC Chat đọc kết quả đó qua Wi-Fi.

Phạm vi hiện tại: đọc bản đồ 8×8 qua USB, xử lý trên máy tính, kiểm tra lần lượt
cảnh trống / một người / hai người trong vùng nhìn. Không có IR hoặc chatbot.
Chưa suy ra số người của cả phòng từ một hướng nhìn.

Thông số cửa đã cung cấp: rộng 0.8 m, cao 1.9 m. Xem bước đặt cảm biến tiếp theo
trong [MOUNTING.md](MOUNTING.md). Cần lấy lại nền sau khi đổi vị trí lắp.

Người dùng đã làm rõ hiện chỉ mô phỏng lối đi, chưa gắn ở cửa thật. Giao diện
có hai vùng A/B để căn đường đi: chia theo cột hoặc hàng, chỉ xét khoảng cách
100–1000 mm và gần hơn nền >=150 mm. Mỗi vùng cần >=16 ô nền đã biết và >=70%
trong số đó có phép đo hiện tại. Có tín hiệu khi >=5 ô thay đổi; nhả khi <=2 ô
trong ít nhất 350 ms. Thiếu nền/phép đo hoặc không có khung mới trong 800 ms
được báo chưa rõ. Đây là công cụ chẩn đoán, chưa phát sự kiện vào/ra.

Nếu >=5 ô trong một vùng đo thấy vật gần hơn nền ở dưới 100 mm, vùng đó được
báo chưa rõ kèm thông báo vật quá sát, thay vì hiểu là trống. Khi kiểm tra bằng
tờ giấy/bìa, đặt khoảng 30–40 cm và đối chiếu bằng thước khi số đo không khớp.

Phần A/B hiện chạy trên trình duyệt; máy chủ vẫn nhận và xử lý đầy đủ khung
5 Hz. A/B chưa được dùng làm bộ đếm và chưa được kiểm định tốc độ đi bình thường.

## Chạy

Trong PowerShell:

```powershell
& 'D:\hoan datn\People_Count_Local\Start-People.ps1' -SerialPort COM9
```

Mở <http://127.0.0.1:8766>. Chỉ một chương trình được giữ cổng COM: đóng Serial
Monitor khi dùng máy chủ. Nếu đổi cổng, chọn lại trên giao diện. Dừng bằng
`Stop-People.ps1`. Máy chủ chỉ lắng nghe loopback, không dùng cloud.

## Quy trình thử

1. Giữ cảm biến cố định, nhìn thoáng vào cảnh nền cách khoảng 1–2 m.
2. Đưa người ra khỏi vùng nhìn. Xác nhận ô trống rồi bấm Lấy nền; chờ 45 khung (~9 giây).
3. Khi trống, kiểm tra số ứng viên 0. Một người vào, giữ vài giây: đối chiếu với 1.
4. Hai người đứng tách nhau, không che nhau: đối chiếu với 2. Trở lại trống: kiểm tra 0.
5. Nếu đổi góc, vị trí cảm biến hoặc board khởi động lại, lấy lại nền.

Không tự lấy nền khi khởi động: một người đứng yên có thể bị học nhầm thành nền.
Mất dữ liệu được hiển thị chưa rõ, không phải không có người.

## Thuật toán đang thử

- Nền: median 45 khung, ít nhất 30 mẫu/ô, độ dao động p90–p10 <150 mm, ít nhất 40 ô nền ổn định.
- Ô hợp lệ: có mục tiêu, status 5 hoặc 9, khoảng cách 20–4000 mm. Học nền chỉ dùng status 5.
- Gần hơn nền >300 mm để bật, <200 mm để nhả.
- DBSCAN trên `(hàng, cột, khoảng cách / 250 mm)`, eps 1.5, min_samples 2, cụm tối thiểu 6 ô.
  Mỗi cụm cần ít nhất 3 ô thật sự gần hơn nền. Ô chưa có nền ổn định có thể nối
  những ô này khi độ sâu hiện tại phù hợp; ô đã biết là nền không được nối vào.
  Nếu có ít nhất 3 ô gần hơn nền nhưng chưa gom được cụm, báo chưa rõ thay vì 0.
- Kalman vận tốc không đổi và ghép tối ưu bằng `scipy.optimize.linear_sum_assignment`.
  Xác nhận sau 3 lần thấy; giữ quỹ đạo mất tạm tối đa 1.2 giây.
- Khi hai quỹ đạo đã biết nhập cụm, báo chưa rõ. Hai người nhập sẵn từ đầu vẫn
  có thể chỉ tạo một cụm; một người có thể tạo hai cụm. Chưa có mô hình phân loại người.

Đây là bộ tách và theo dõi ứng viên hình học, cần hiệu chỉnh bằng dữ liệu gán nhãn
thực tế trước khi đánh giá độ chính xác đếm người. Các ngưỡng trên là giá trị thử.

Mã có nền tảng đếm qua hai vùng ở cửa nhưng **chưa đưa chức năng này lên giao diện**.
Bước tiếp theo sau kiểm tra vùng nhìn là chọn vị trí lắp cố định ở cửa, hướng vào/ra,
số người ban đầu và kiểm tra tất cả lối ra vào.

## Firmware chỉ cảm biến

`firmware/VL53L8CX_S3_Stream`: SDA GPIO8, SCL GPIO9, USB CDC bật, 115200 baud;
8×8, 5 Hz, I²C 100 kHz. Dùng lớp truyền cục bộ đã thử với module này.
JSON một khung mỗi dòng gồm `boot_id`, `seq`, `t_ms`, `distance_mm[64]`,
`target_status[64]`, `nb_target_detected[64]`.
Không ghi NVS hoặc nhận lệnh điều khiển thiết bị. Khi mất khung, thử khởi tạo lại.

## Kiểm tra phần mềm

```powershell
& 'D:\hoan datn\People_Count_Local\.venv\Scripts\python.exe' -m unittest -v test_people
```

Các phép thử nhân tạo không chứng minh độ chính xác trên người thật. Kết quả phần
cứng và từng bước thử được ghi trong `VERIFICATION.md` khi đã quan sát được.
