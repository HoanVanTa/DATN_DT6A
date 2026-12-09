# OLED 0,96 inch và LED báo phát IR

Firmware `SmartIR_Multi_AC.ino` dùng OLED **128×64 I²C, SSD1306, 4 chân**. Khi mua, chọn module ghi rõ SSD1306 và chạy được ở 3,3 V. Kích thước 0,96 inch và địa chỉ I²C chưa đủ để phân biệt SSD1306 với SH1106.

## Nối dây

| Cụm | Chân module | Đấu vào board |
|---|---|---|
| OLED | VCC, GND | 3,3 V từ U2 trên board V3, GND chung |
| OLED | SDA, SCL | GPIO41, GPIO42 |
| DHT11 | VCC, GND, OUT/DATA | 3,3 V nếu module hỗ trợ mức này, GND chung, **GPIO15 (OUT/DATA)** |
| LED báo màu đỏ | Anode (+), cathode (−) | `GPIO7 → trở 1 kΩ → anode`, `cathode → GND` |
| KY-022, TSAL6200 | OUT, điều khiển S8050 | GPIO4 thu, GPIO5 phát |
| VL53L8CX | SDA, SCL | GPIO8, GPIO9 trên bus riêng |

Đọc chữ in trên module trước khi cắm. Đầu OLED của board V3, từ C27 đến C30 hàng R32, theo thứ tự **GND, 3V3, SCL, SDA**. Firmware dò OLED ở `0x3C` và `0x3D` trên `Wire1` ở 100 kHz, gửi từng phần của khung hình và thử kết nối lại khi truyền lỗi.

DHT11 dùng một dây tín hiệu. Nếu tận dụng đầu cắm SHT3x cũ, nối OUT vào dây GPIO15 và để hở dây GPIO16. Với cảm biến rời chưa có điện trở kéo lên, gắn **10 kΩ từ OUT lên 3,3 V**. Nếu module cần nguồn 5 V, dùng bộ chuyển mức hai chiều giữa OUT và GPIO15. Đặt DHT11 ở chỗ thoáng, cách ESP và bộ nguồn để giảm sai số do tự làm nóng. [Cách nối DHT11](https://learn.adafruit.com/dht/connecting-to-a-dhtxx-sensor)

### Nếu lắp theo board đục lỗ V3

[Bản vẽ V3](../output/phan-cung-board-12x18/V3_MOT_MAT_HAI_CAU_0R/HUONG_DAN_V3.md) đặt sẵn `R_LED` 1 kΩ và `D_LED`. Bản vẽ gốc lấy xung GPIO5 qua `RJ1`. Chuyển đầu vào `R_LED` sang GPIO7 theo các bước sau.

1. **Bỏ RJ1** giữa C20/R7 và C22/R7. Nếu đã hàn thì tháo RJ1 trước khi nối GPIO7.
2. Nối bằng dây bọc cách điện từ GPIO7 ở **C8/R7 (i07)** đến **C20/R7 (W07)**, giữ đoạn W04 từ W07 tới R_LED ở C20/R5. Dây bọc có thể đi mặt linh kiện, hàn hai đầu ở mặt dưới. `RJ2` giữ như bản vẽ.
3. Khi đã ngắt nguồn và tháo ESP khỏi đế, đo thông mạch từ pad GPIO7 tới đầu vào R_LED, rồi kiểm tra GPIO7 và GPIO5 không chập nhau. Không hàn cầu trực tiếp từ C20/R7 tới C22/R7 ở mặt dưới vì đường SDA41 đi qua lỗ ở giữa.

Các tọa độ trên tính theo mặt linh kiện như V3. Hình và CSV của bộ V3 lưu sơ đồ gốc, dùng các bước trên cho nhánh LED GPIO7.

## OLED hiển thị gì

- Hàng trên hiển thị số ô hồ sơ 1–8, chế độ `AUTO` hoặc `TAY`, và trạng thái Wi-Fi. Khi đang học hoặc thử mã, góc trái hiện `THIET LAP`.
- Hai ô lớn `SO NGUOI` và `LENH DH` lần lượt hiển thị số người từ bộ đếm SR05 và nhiệt độ đặt, `BAT` hoặc `TAT`. `--` là chưa có số hoặc trạng thái lệnh hợp lệ.
- `PHONG` hiển thị nhiệt độ và độ ẩm đo từ DHT11. Khi chưa có số đo hợp lệ, hàng này hiện `PHONG --C --%RH`.
- `VAO` và `RA` hiện đồng thời tổng lượt đã ghi nhận kể từ khi xác nhận số người ban đầu.
- Hàng cuối giữ lời nhắc đang cần xử lý, chẳng hạn `MO TAB DEM NGUOI` hoặc `THAO TAC TREN WEB`. Khi bộ đếm đã sẵn sàng và cửa trống, hàng này hiển thị trạng thái radar.
- `DA PHAT IR` khoảng 1,5 giây sau khi firmware phát thành công. LED đỏ chớp khoảng 60 ms cho mỗi lần gửi, kể cả phát thử bộ mã. Hai dấu hiệu này xác nhận phía phát. Kiểm tra điều hòa qua tiếng bíp, cánh gió hoặc trạng thái dàn lạnh.

## Rà linh kiện cần có

- Để bổ sung hai chức năng, chuẩn bị một OLED SSD1306, một LED thường màu đỏ, một trở 1 kΩ và một đoạn dây bọc. Tận dụng LED/trở có sẵn nếu đã mua theo BOM V3. Có thể thử OLED và LED trước, rồi cắm thêm DHT11 khi cần số đo phòng.
- Để lắp hoàn chỉnh theo V3, đối chiếu bộ 5 V → 3,3 V, cầu chì 1 A, công tắc, jumper JP1, tụ lọc và đầu cắm ToF có khóa. Đo đầu ra U2 trước khi cắm module. V3 dùng GND chung và tách hai đầu ra 3,3 V của U2 và ESP. Kiểm tra đầu adapter và jack cùng cỡ 5,5 × 2,1 mm hoặc 5,5 × 2,5 mm thực tế.
- Dây VL53L8CX dài 50–60 cm dùng 100 kHz như V3. Bố trí 10 µF và 100 nF sát đầu cảm biến, đi dây gọn và giữ chặt đầu cắm. Hai bus cần pull-up lên 3,3 V. Kiểm tra các trở trên module trước, dự phòng một cặp 4,7 kΩ cho mỗi bus khi bus tương ứng thiếu pull-up.

## Nạp và thử

1. Cài `Adafruit SSD1306`, `Adafruit GFX Library`, `Adafruit BusIO`, `DHT sensor library` của Adafruit và `Adafruit Unified Sensor` trong Library Manager.
2. Nạp theo [hướng dẫn Arduino](NAP_ARDUINO.md) với cấu hình phân vùng hiện có và `Erase All Flash` ở `Disabled`. Khi dùng USB, mở JP1 theo quy trình cấp nguồn của V3.
3. Mở Serial Monitor 115200 và gõ `i2c`. `frames_sent` đếm số khung OLED đã truyền đủ. `room_sensor` là `dht11`, `room_gpio` là `15`. DHT11 đọc mỗi 5 giây, kể cả khi OLED chưa kết nối. `room_status` là `waiting` trước lần đọc đầu, `ok` khi có số đo, `read_failed` khi lần đọc lỗi hoặc `task_failed` khi tác vụ đọc không khởi động được. Khi số đo hợp lệ, log có `temperature_c` và `humidity_pct`. Sau khi nạp, rút USB rồi chuyển sang nguồn adapter. Xem IP của ESP32 trong router hoặc gõ `network` ở Serial Monitor khi dùng USB. Cổng API là `8080`.
4. Chọn hồ sơ đã lưu rồi bấm một lệnh IR trên web. Quan sát LED chớp một lần và OLED báo `DA PHAT IR`, sau đó đối chiếu phản hồi điều hòa. Thử tiếp lệnh hợp lệ thứ hai và kiểm tra web vẫn nhận khung ToF. Bấm chọn hồ sơ hoặc học tín hiệu từ remote sẽ không làm LED báo phát chớp.

Xem thư viện dùng cho OLED và DHT11. [SSD1306 của Adafruit](https://github.com/adafruit/Adafruit_SSD1306) · [DHT sensor library của Adafruit](https://github.com/adafruit/DHT-sensor-library)
