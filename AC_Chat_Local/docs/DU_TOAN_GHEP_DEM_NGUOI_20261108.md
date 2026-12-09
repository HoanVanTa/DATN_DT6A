# Dự toán ghép VL53L8CX, web chat, OLED và IR lên một ESP32-S3

Đã đọc lại chat **Hướng dẫn đếm người bằng VL53L8CX** (thread `01a18169-1086-7c21-bff2-e231c55c7e0b`), cùng mã tại `D:\hoan datn\People_Count_Local`. Đây là tính toán từ mã nguồn và bản ELF hiện có; chưa ghép/nạp firmware hoặc đo tải trên ESP32.

## Phần đếm đang có

- ESP32 chỉ đọc VL53L8CX 8×8, 5 Hz, I²C 100 kHz, rồi gửi khung qua USB.
- `edge.py` trên máy tính dùng NumPy, SciPy và scikit-learn: lấy nền 45 khung, phân cụm DBSCAN theo hàng/cột/độ sâu, Kalman 6 trạng thái và ghép tối ưu.
- Phần A/B trong JavaScript giúp căn lối đi; hiện chưa phát sự kiện vào/ra hoặc đưa ra số người phòng.
- Lượt giấy cuối chat ghi nhận A và B có tín hiệu 19/21 khung. Đây là xác nhận hai vùng có thể nhận vật, chưa xác nhận bộ đếm người hoặc độ chính xác khoảng cách.
- `VERIFICATION.md` còn ghi các lần hai người không tạo được hai cụm ổn định. Cần hoàn thiện/kiểm định thuật toán bên cạnh kiểm tra tải phần cứng.

## Bộ nhớ

| Hạng mục | Giá trị | Căn cứ |
|---|---:|---|
| Firmware IR/Wi-Fi hiện tại | 1.196.741 byte flash, 144.576 byte biến tĩnh | Log build hiện hành |
| Cả hai bộ giao diện sau gzip | 36.534 byte | Nén từng HTML/CSS/JS hiện tại; chưa phải UI đã ghép |
| `tof` và `ranges` | 2.756 + 1.360 = 4.116 byte RAM | Kích thước symbol trong ELF cảm biến hiện có |
| Blob firmware nạp cho cảm biến | 86.016 byte flash | Symbol `VL53L8CX_FIRMWARE`, nằm trong `.rodata` |
| Nền 45 khung ×64 ô, uint16 | 5.760 byte RAM | Phương án C++; giá trị 0 đánh dấu mẫu không hợp lệ |
| Ma trận khoảng cách DBSCAN float32 64×64 | 16.384 byte RAM | Phương án có lưu ma trận; có thể bỏ bộ đệm bằng cách tính lại |
| OLED đơn sắc 128×64, một framebuffer | 1.024 byte RAM | Tính theo 1 bit/điểm ảnh; chưa gồm driver/font |

Một phương án cấp phát cố định, giả định tối đa bốn quỹ đạo, cộng bộ đệm khung/nền, trạng thái Kalman và vùng tính toán tạm, dự toán **30.964 byte RAM tăng thêm** so với lõi IR. Bốn quỹ đạo là giới hạn thiết kế để dự toán, không phải cam kết đếm chính xác bốn người. Nếu bỏ ma trận khoảng cách DBSCAN, khoản dự toán này giảm 16.384 byte.

Con số trên không phải tổng RAM khi chạy. Chưa bao gồm heap Wi-Fi/HTTP, session, task stack và các phần cấp phát chưa được ghép. Không cộng thẳng toàn bộ hai file firmware cũ vì chúng chứa nhiều thư viện chung. Cấu hình IR hiện dùng flash 4 MB, vùng app 2 MB, PSRAM disabled; chưa tính 8 MB PSRAM vào ngân sách khả dụng.

## Tính toán và thời gian I²C

64 ô ×5 Hz = 320 phép xét ô mỗi giây. Một vòng so khoảng cách tất cả cặp cho DBSCAN có 64²×5 = **20.480 cặp/giây**. Đây là số lượng công việc sơ bộ, không phải phần trăm CPU hoặc thời gian thực thi đã đo. Kalman/ghép quỹ đạo cần viết lại với kích thước giới hạn, không mang nguyên NumPy/SciPy/sklearn lên firmware Arduino.

Theo logic `vl53l8cx_start_ranging` của ULD 1.3.0 đang dùng, 8×8, một target/ô:

| Cấu hình đầu ra | Byte dữ liệu/khung | Chunk 32 byte | Thời gian truyền I²C 100 kHz dự toán |
|---|---:|---:|---:|
| Các trường đang bật mặc định | 1.444 | 46 | 146,52 ms |
| Chỉ distance, target status, number of targets + header bắt buộc | 320 | 10 | 32,40 ms |

Công thức: `(byte dữ liệu + 4×số chunk)×9 / 100.000`. Bốn byte gồm địa chỉ ghi/đọc và hai byte thanh ghi. Chưa gồm overhead START/STOP, chờ thiết bị, polling, retry hoặc CPU driver. Đây không phải kết quả đo bus thực tế.

Ở 5 Hz, chu kỳ là 200 ms. Giữ nguyên các trường thừa hiện tại làm thời gian đọc chiếm phần lớn chu kỳ; giảm đầu ra là hướng ưu tiên trước khi đổi tần số bus. ST có hỗ trợ tắt các đầu ra không dùng và khuyến nghị giữ target status/number of targets để đánh giá phép đo: [UM3109, mục 5.2](https://www.st.com/resource/en/user_manual/um3109-a-guide-to-using-the-vl53l8cx-timeofflight-multizone-ranging-sensor-with-enhanced-ranging-performance-stmicroelectronics.pdf).

## Cách ghép phù hợp

- Một firmware chung, một web có các mục chat, hồ sơ và bản đồ/đếm người. Trình duyệt vẽ giao diện và lưu lịch sử chat có giới hạn.
- Đọc cảm biến, lấy nền, phân cụm/theo dõi hoặc máy trạng thái A/B và lưu số người phải chạy trên ESP32 để tiếp tục hoạt động khi đóng web.
- Logic Auto nhận số người kèm chất lượng/độ mới dữ liệu, áp dụng ngưỡng và thời gian ổn định; dùng cùng bộ lập lệnh IR như Manual. Gửi IR khi mục tiêu đã ổn định và thay đổi.
- Xếp lịch đọc I²C, web, OLED và xử lý IR; bộ đệm cố định, cập nhật OLED/web theo nhịp riêng. Cần kiểm tra cấp phát động và độ trễ khi thu IR, lưu hồ sơ và khởi tạo lại cảm biến.
- Kiểm định chuỗi A/B, một người, hai người, quay đầu, nhập cụm, mất khung và mất điện. 5 Hz từng dùng để thử chậm chưa xác nhận đủ cho tốc độ đi bình thường.

Kết luận: **có cơ sở để ghép trên ESP32-S3 hiện có**, nhưng phải port phần thuật toán và tối ưu đường đọc cảm biến. Chưa thể tuyên bố bản tích hợp chạy ổn định hoặc đếm đúng chỉ từ ngân sách này.

Phép tính tái lập: `D:\hoan datn\IR_People_Combined_Estimate_20261108\estimate_resources.py`; dữ liệu chi tiết trong `resource_estimate.json` cùng thư mục. Không thay đổi hay nạp lại firmware của người dùng trong lượt đánh giá này.
