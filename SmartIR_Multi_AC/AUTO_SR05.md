# Đếm người qua cửa bằng hai SR05

**Phương án đã chốt 17/11/2026:** Khối đếm người của SmartIR Multi-AC dùng hai cảm biến siêu âm SR05/SRF05 thay cho VL53L8CX. A đặt ở phía ngoài phòng, B ở phía trong. **A → B = vào (+1); B → A = ra (−1).** ESP32-S3 tự đếm; web hiển thị khoảng cách của từng cảm biến và lượt qua cửa.

| Module | TRIG | ECHO qua chia áp | VCC và GND |
|---|---|---|---|
| SR05 A · ngoài phòng | GPIO11 | GPIO12 | 5 V, GND chung |
| SR05 B · trong phòng | GPIO13 | GPIO14 | 5 V, GND chung |

Tắt nguồn trước khi đổi dây. Tháo VL53L8CX khỏi đầu nối cũ `J_TOF`; đầu đó dùng 3,3 V và I²C. Mỗi dây ECHO có một mạch chia áp riêng: `ECHO → 2,2 kΩ → GPIO`, từ cùng điểm GPIO nối `3,3 kΩ → GND`. Điện áp 5 V của ECHO giảm còn khoảng 3 V ở GPIO. Nối theo tên chân in trên module; để hở chân OUT/MODE dư khi chạy TRIG/ECHO riêng. Tham khảo [tài liệu SRF05](https://www.robot-electronics.co.uk/htm/srf05tech.htm) và [datasheet ESP32-S3](https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf).

Gắn A và B dọc theo hướng đi, cách nhau khoảng 40–60 cm để bắt đầu thử. Hướng hai mặt đo ngang qua lối đi về một mặt cố định, đủ xa để cửa trống cho khoảng cách ổn định ít nhất 50 cm. ESP32 kích A và B luân phiên, cách 50 ms, để giảm nhiễu giữa hai cảm biến. [Cách nối OLED, DHT11 và IR](OLED_VA_LED_IR.md)

1. Nạp `SmartIR_Multi_AC.ino` theo [hướng dẫn Arduino](NAP_ARDUINO.md). Serial Monitor 115200 cho xem `sr05_frame` với `a_mm` và `b_mm`; giá trị 0 là không có echo hợp lệ.
2. Kết nối ESP32-S3 với AC Chat qua Wi-Fi. Trong **Đếm người**, để cả hai vùng trống rồi bấm **Lấy nền trống**. Kiểm tra hai ô A/B có số đo và thay đổi khi đưa tay lần lượt vào từng vùng.
3. Khi cửa trống, xác nhận số người thực tế đang ở trong phòng. Đi từng người qua A → B, rồi đi ngược lại B → A để đối chiếu. Sau đó thử bước vào một vùng rồi quay đầu; số người phải giữ nguyên.
4. Khi số đếm đã ổn định, chọn hồ sơ điều hòa rồi bật **Tự động theo số người**. Nếu hai cảm biến cùng phát hiện mà không xác định được thứ tự, hoặc mất số đo trong lúc qua cửa, hãy đối chiếu lại và xác nhận số người. AUTO chờ số đếm hợp lệ trước khi phát IR.

Lấy lại nền khi dời cảm biến. Sau khi ESP32 khởi động lại, xác nhận lại số người thực tế. Phương án này dùng cho từng người qua cửa lần lượt; đi sát nhau hoặc đi song song có thể làm sai số.
