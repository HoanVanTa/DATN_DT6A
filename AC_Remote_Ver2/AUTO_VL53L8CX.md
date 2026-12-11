# ESP32-S3 đếm người qua cửa và tự điều khiển điều hòa

**Tài liệu bản cũ.** Firmware hiện tại chuyển sang [hai cảm biến SR05](AUTO_SR05.md).

Ở bản VL53L8CX, ESP32 đọc ma trận 8×8 ở 5 Hz, theo dõi vật thể qua hai vùng cửa và cập nhật số người trong phòng.

| Số người đã xác nhận | Quy tắc mặc định |
| --- | --- |
| 0 | Tắt điều hòa sau 5 phút phòng trống liên tục |
| 1–2 | Bật làm mát ở 27°C |
| 3–4 | Bật làm mát ở 26°C |
| 5 trở lên | Bật làm mát ở 25°C |

Số người phải ổn định 30 giây khi cửa đã trống. Hai lệnh IR cách nhau tối thiểu 3 phút. Nếu đang có lượt đi qua, mất khung đo, đếm không chắc hoặc chưa nhập số ban đầu, bo chờ và giữ trạng thái điều hòa. Khi dữ liệu bị gián đoạn, xác nhận lại số người thực tế trước khi tiếp tục. Radar LD2410C có thể dùng để đối chiếu hiện diện trên web; chế độ này lấy số người từ VL53L8CX.

1. Dùng mạch hiện có: VL53L8CX `SDA → GPIO8`, `SCL → GPIO9`, `GND chung`, cấp nguồn theo module; mạch phát IR `GPIO5`, mắt thu `GPIO4`. Làm theo [thiết lập Arduino IDE](NAP_ARDUINO.md) hoặc chạy `NAP_FIRMWARE.cmd` nếu cần nạp. Giữ bảng phân vùng 4 MB/FFat và tắt tùy chọn xóa toàn flash.
2. Khởi động lại [AC Chat Local](../AC_Chat_Local/CHAY_CHATBOT.cmd) để tải bản web hỗ trợ AUTO trên bo. Vào `http://127.0.0.1:8000`, chọn đúng hồ sơ điều hòa. Dùng nút điều khiển thủ công để thử bật, tắt và ba mức nhiệt trước khi bật AUTO. Với hồ sơ cần biết trạng thái bật/tắt cũ, dùng thao tác **Đồng bộ** theo trạng thái thực tế.
3. Mở **Đếm người**. Chờ bản đồ 8×8 cập nhật, giữ vùng cửa trống để **Lấy nền**, rồi dùng **Căn chiều đi vào**. Khi cửa trống, nhập số người thực tế trong phòng và chọn **Xác nhận số ban đầu**.
4. Thử từng người đi vào và đi ra, chờ vùng cửa trống giữa hai lượt. Đối chiếu số trong phòng và hai bộ đếm lượt. Thử thêm một lượt quay đầu và kiểm tra số không đổi. Nếu chiều bị ngược, căn lại chiều và nhập lại số ban đầu.
5. Vào **Tự động theo số người**, chỉnh quy tắc nếu cần rồi bấm **Bật tự động**. Có thể bật/tắt bằng `auto on`, `auto off`, hoặc xem trạng thái với `auto status` trong Serial Monitor (115200, Newline). Đóng web và thử thêm một lượt qua cửa để xác nhận bo chạy độc lập. Kiểm tra tiếng bíp và trạng thái thực tế trên điều hòa; báo cáo IR chỉ xác nhận bo đã phát.

Quy tắc được lưu trên ESP32, nhưng AUTO mặc định tắt khi bo khởi động lại. Nền và chiều đã lưu được tải lại; số ban đầu phải xác nhận lại vì có thể đã có người qua cửa trong lúc mất điện. Lệnh điều khiển thủ công qua web hoặc Serial, lệnh đồng bộ và đổi hồ sơ sẽ dừng AUTO. Một số remote gốc có thể không được mắt thu giải mã, vì vậy tắt AUTO trước nếu muốn tự điều khiển bằng remote gốc.

Nếu vẫn thấy `sensor_not_found_check_SDA8_SCL9`, `stage: probe_0x29` hoặc không thấy khung `tof_frame`, xử lý kết nối I²C trước. Không dùng số 0 để thay cho dữ liệu bị thiếu. Khi lắp, ưu tiên luồng một người qua cửa mỗi lượt; hai người đi sát nhau có thể bị gộp thành một cụm.
