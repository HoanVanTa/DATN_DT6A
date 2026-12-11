# Bản ghép điều hòa + đếm người, LED RGB tắt khi khởi động

> Hướng dẫn cho bản VL53L8CX cũ. Xem [bản hiện tại](NAP_ARDUINO.md) và [đấu dây hai SR05](AUTO_SR05.md).

Bản sửa ngày 09/11/2026 nằm ngay trong thư mục `D:\hoan datn\SmartIR_Multi_AC`. LED RGB được gửi màu đen ngay đầu `setup()`, sau đó trả tài nguyên RMT và giữ chân dữ liệu LED ở mức LOW. Với cấu hình `ESP32S3 Dev Module` trên máy này, chân LED là GPIO48. Phần IR RX4/TX5, cảm biến SDA8/SCL9 và kết nối Wi-Fi vẫn chạy cùng một ESP32-S3.

Bản sửa LED đã biên dịch thành công với core ESP32 3.3.12: mã 1.319.437 byte (62%), biến toàn cục 150.456 byte (45%). Bản sửa hiện ở máy tính, chưa được nạp xuống bo trong lượt sửa LED này. Bạn thực hiện các bước Upload dưới đây để áp dụng.

## 1. Arduino IDE và thư viện

Tại thời điểm kiểm tra 09/11/2026, bản IDE ổn định mới nhất là **Arduino IDE 2.3.10**. Tải bản Windows từ https://www.arduino.cc/en/software/ nếu muốn cập nhật. Máy đang dùng 2.3.6 vẫn có thể nạp firmware; việc đổi IDE không tự giải phóng cổng COM.

Trong Boards Manager, giữ **esp32 by Espressif Systems 3.3.12**, là bản đã dùng kiểm tra dự án. Trong Library Manager cần **STM32duino VL53L8CX 2.1.0**; máy này đã cài. Thư viện IR được đóng kèm trong folder, không cần thay thư viện IR toàn cục.

Nguồn phiên bản IDE: https://github.com/arduino/arduino-ide/releases/tag/2.3.10 .

## 2. Chuẩn bị USB để nạp

1. Tắt adapter và mở JP1 nếu mạch dùng jumper này. Sau đó cắm cáp dữ liệu vào cổng USB native trên bo.
2. Chọn cổng COM thực tế. Máy tính này trước đây nhận bo là **USB Serial Device (COM9)**.
3. Đóng **Serial Monitor** và **Serial Plotter**. Nếu bản web cũ còn giữ USB, bấm **Ngắt USB để nạp** trong tab **Đếm người** hoặc dừng máy chủ Python cũ.

## 3. Mở đúng sketch và chọn cấu hình

Đóng rồi mở lại sketch để Arduino đọc bản sửa mới trên ổ đĩa. Mở:

`D:\hoan datn\SmartIR_Multi_AC\SmartIR_Multi_AC.ino`

Giữ nguyên cả folder, đặc biệt `src`, `partitions.csv`, `chat_wifi_private.h` và các tệp `people_sensor.*`. Không nạp chương trình cảm biến riêng lên bo này.

Trong `chat_wifi_private.h`, giữ SSID/mật khẩu Wi-Fi đúng mạng 2.4 GHz của bạn và khóa API hiện có. Máy tính và ESP32 cần liên lạc được qua mạng nội bộ.

Chọn trong menu **Tools**:

| Mục | Giá trị |
|---|---|
| Board | ESP32S3 Dev Module |
| Port | COM9, hoặc COM thực tế của bo |
| USB Mode, nếu menu có mục này | Hardware CDC and JTAG |
| USB CDC On Boot | Enabled |
| Upload Mode | UART0 / Hardware CDC |
| Upload Speed | 115200 |
| CPU Frequency | 240MHz (WiFi) |
| Flash Mode | QIO 80MHz |
| Flash Size | 4MB (32Mb) |
| Partition Scheme | No OTA (2MB APP/2MB FATFS) |
| PSRAM | Disabled |
| Erase All Flash Before Sketch Upload | Disabled |

Không đổi bảng phân vùng và không bật xóa toàn flash để giữ các hồ sơ đã lưu.

## 4. Verify và Upload

1. Nhấn dấu ✓ **Verify** và chờ biên dịch xong. Lần đầu có thể mất vài phút vì có nhiều giao thức điều hòa.
2. Nhấn mũi tên → **Upload**.
3. Kết quả nạp đạt phải có `Hash of data verified` và kết thúc reset, ví dụ `Hard resetting via RTS pin...`, không có `Failed uploading`.
4. Chỉ có dòng `Sketch uses ...` chưa có nghĩa là đã nạp: đó mới là kết quả biên dịch.
5. Nếu báo `Could not open COM9` / `Access is denied`, quay lại bước nhả USB. Nếu kẹt `Connecting...`, giữ BOOT, nhấn rồi thả RST, thả BOOT, chọn lại COM nếu thay đổi rồi thử Upload.

Sau khi firmware mới chạy, LED RGB được yêu cầu tắt. LED nguồn riêng vẫn có thể sáng khi bo được cấp điện.

## 5. Lấy IP của ESP32

1. Mở **Serial Monitor**, chọn **115200 baud** và **New Line**.
2. Chờ ESP32 kết nối Wi-Fi; tìm dòng `[CHAT] http://...:8080`.
3. Hoặc gõ `network` rồi Enter. Khi trả `connected:true`, ghi lại giá trị `ip`. Nếu là `false` / `0.0.0.0`, chờ rồi kiểm tra lại thông tin Wi-Fi.
4. Sau khi nạp và kiểm tra, đóng Serial Monitor và rút USB. Đóng lại JP1 nếu mạch có jumper, rồi bật adapter. Xem IP hiện tại trong danh sách thiết bị trên router để nhập vào web.

IP có thể thay đổi khi chuyển nguồn hoặc khởi động lại. Nếu thử qua USB, gõ `network` trong Serial Monitor để đọc IP. Có thể đặt DHCP reservation cho ESP32-S3 trên router để giữ địa chỉ đã lưu trong web.

## 6. Mở web localhost

1. Mở folder `D:\hoan datn\AC_Chat_Local`.
2. Nếu máy chủ Python cũ đang chạy, dừng bằng Ctrl+C trong cửa sổ máy chủ. Chạy lại **CHAY_CHATBOT.cmd**, giữ cửa sổ này mở và tải lại trang bằng Ctrl+F5.
3. Trong trình duyệt trên máy tính, mở **http://127.0.0.1:8000**; `http://localhost:8000` cũng dùng được.
4. Vào **Điều khiển điều hòa → Kết nối Wi-Fi → Thiết lập** (hoặc nút bánh răng **Thiết lập kết nối**). Trong hộp **Kết nối bộ điều khiển**, chọn **Kết nối ESP32-S3 thật**, nhập `http://IP_VỪA_ĐỌC:8080`. Giữ khóa API đã lưu nếu chưa thay khóa trong firmware. Bấm **Lưu và kiểm tra kết nối**.
5. Mở **Hồ sơ điều hòa**, chọn lại hồ sơ bạn đang dùng. Không cần học lại nếu hồ sơ vẫn còn.
6. Sang **Đếm người**. Chờ **Đã kết nối Wi-Fi** và xem trạng thái VL53L8CX, LD2410C.
7. Khi có bản đồ 8×8 cập nhật, cố định cảm biến, để trống vùng nhìn và xác nhận cảnh trống trước khi bấm **Lấy nền trống**. Chỉ xác nhận số người ban đầu sau khi đã đối chiếu thực tế.

Điều khiển điều hòa và đọc cảm biến dùng chung kết nối Wi-Fi tới ESP32-S3. Máy chủ tiếp tục đọc cảm biến khi đổi tab.

## 7. Cho số người điều khiển điều hòa tự động

Chỉ có một máy chủ web ở cổng 8000. Hai dòng cùng địa chỉ trong console cũ là dòng thông báo của file CMD và dòng của Python, không phải hai web độc lập. Bản chạy mới chỉ in địa chỉ một lần.

**VL53L8CX + LD2410C → ESP32-S3 xử lý → Wi-Fi → web localhost.** ESP32-S3 tiếp tục đếm khi còn nguồn và cảm biến còn đo, kể cả khi web đóng hoặc Wi-Fi mất. Khi mạng trở lại, web đọc số đếm hiện tại trên bo. Máy chủ Python cần chạy để xem dữ liệu và dùng AUTO điều hòa. Xem [cách thiết lập và thử khi rút USB](../AC_Chat_Local/docs/CHAT_VA_TU_DONG_THEO_SO_NGUOI.md).

1. Kiểm tra web đã nhận khung đo qua Wi-Fi. Nếu có `sensor_not_found_check_SDA8_SCL9`, kiểm tra dây SDA/GPIO8, SCL/GPIO9, GND chung và nguồn VL53L8CX.
2. Ở **Đếm người**, lấy nền trống sau khi xác nhận vùng nhìn thực sự trống. Chờ dữ liệu có chất lượng tốt.
3. Mở **Thiết lập đếm qua cửa**, chọn **Đếm lượt qua cửa → số trong phòng**, chọn trục di chuyển và chiều đi vào A → B hoặc B → A theo vị trí đặt cảm biến, rồi **Lưu cách đếm**.
4. Nhập **Số người thực tế đang ở trong phòng**, đánh dấu **Tôi đã kiểm tra số người thực tế**, bấm **Xác nhận số ban đầu**. Không tự điền 0 nếu trong phòng vẫn có người.
5. Sang **Điều khiển điều hòa → Tự động theo số người**. Kiểm tra quy tắc rồi bấm **Bật tự động**. Quy tắc mặc định hiện tại: 1–2 người yêu cầu 27°C; 3–4 người 26°C; từ 5 người 25°C; chờ nhóm số đếm ổn định 30 giây, cách hai lệnh ít nhất 180 giây.
6. Cho một người đi qua cửa và đối chiếu lượt vào/ra thực tế. Khi số đếm hợp lệ và đủ thời gian ổn định, nhật ký sẽ báo quyết định tự động và kết quả ESP32 phát IR.

Chế độ **Chỉ theo dõi cụm trong vùng nhìn** hiển thị các cụm trước cảm biến. Bộ điều khiển tự động hiện dùng số người trong phòng từ chế độ qua cửa, cần số ban đầu đã được xác nhận. Mất khung đo làm số đếm phòng không còn hợp lệ; hệ thống chờ kiểm tra lại thay vì suy thành phòng trống. Điều khiển thủ công tắt chế độ tự động; muốn dùng tiếp cần chủ động bật lại.
