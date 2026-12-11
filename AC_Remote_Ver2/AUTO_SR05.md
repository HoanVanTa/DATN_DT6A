# Đếm người qua cửa bằng hai SR05

**Phương án đã chốt 17/11/2026:** Khối đếm người của SmartIR Multi-AC dùng hai cảm biến siêu âm SR05/SRF05 thay cho VL53L8CX. A đặt ở phía ngoài phòng, B ở phía trong. **A → B = vào (+1); B → A = ra (−1).** ESP32-S3 tự đếm; web hiển thị khoảng cách của từng cảm biến và lượt qua cửa. Khi đếm thật, mỗi mắt chỉ báo chắn khi đo được từ **3 đến 12 cm** tính từ mặt cảm biến trong hai mẫu liên tiếp. Nền cửa trống dùng để kiểm tra hai mắt có số đo ổn định lúc thiết lập.

| Module | TRIG | ECHO qua chia áp | VCC và GND |
|---|---|---|---|
| SR05 A · ngoài phòng | GPIO11 | GPIO12 | 5 V, GND chung |
| SR05 B · trong phòng | GPIO13 | GPIO14 | 5 V, GND chung |

Tắt nguồn trước khi đổi dây. Tháo VL53L8CX khỏi đầu nối cũ `J_TOF`; đầu đó dùng 3,3 V và I²C. Mỗi dây ECHO có một mạch chia áp riêng: `ECHO → 2,2 kΩ → GPIO`, từ cùng điểm GPIO nối `3,3 kΩ → GND`. Điện áp 5 V của ECHO giảm còn khoảng 3 V ở GPIO. Nối theo tên chân in trên module; để hở chân OUT/MODE dư khi chạy TRIG/ECHO riêng. Tham khảo [tài liệu SRF05](https://www.robot-electronics.co.uk/htm/srf05tech.htm) và [datasheet ESP32-S3](https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf).

Gắn A và B dọc theo hướng đi, cách nhau khoảng 40–60 cm để bắt đầu thử. Hướng hai mặt đo ngang qua lối đi về một mặt cố định, đủ xa để cửa trống cho khoảng cách ổn định ít nhất 50 cm. ESP32 kích A và B luân phiên, cách 35 ms, tương ứng khoảng 70 ms cho một cặp đo. [Cách nối OLED, DHT11 và IR](OLED_VA_LED_IR.md)

1. Nạp `AC_Remote_Ver2.ino` theo [hướng dẫn Arduino](NAP_ARDUINO.md). Serial Monitor 115200 cho xem `sr05_frame` với `a_mm` và `b_mm`; giá trị 0 là không có echo hợp lệ.
2. Mở web Smart Room trên ESP32. Trong **Thiết lập đếm qua cửa**, để cả hai vùng trống rồi bấm **Lấy nền trống**. ESP32 lấy trung vị khi đủ 15 cặp đo ổn định trong 21 cặp gần nhất. Nếu lấy nền lại thất bại, bo giữ nền cũ. Kiểm tra hai ô A/B có số đo và thay đổi khi đưa tay lần lượt vào từng vùng.
3. Khi cửa trống, xác nhận số người thực tế đang ở trong phòng. Đi từng người qua A → B, rồi đi ngược lại B → A để đối chiếu. Sau đó thử bước vào một vùng rồi quay đầu; số người phải giữ nguyên.
4. Khi số đếm đã ổn định, chọn hồ sơ điều hòa rồi bật **Tự động theo số người**. Nếu hai cảm biến cùng phát hiện mà không xác định được thứ tự, hoặc mất số đo trong lúc qua cửa, hãy đối chiếu lại và xác nhận số người. AUTO chờ số đếm hợp lệ trước khi phát IR.

Sau khi một mắt đã nhận và vùng cửa trống, bộ đếm chờ mắt còn lại tối đa 15 giây trong giới hạn 20 giây cho cả lượt. Khi mắt thứ hai đã nhận, bo chốt chiều và cập nhật số người sau khi cả hai mắt trống. Nếu chỉ có một mắt nhận rồi hết thời gian chờ, bộ đếm giữ nguyên số người.

Khi điều hòa đang tắt, AUTO dùng số người đã xác nhận hoặc số đếm A/B sau khi chốt lượt. Nếu phòng cần làm mát và số người, mức nhiệt ổn định 8 giây, bo phát lệnh bật ở mức nhiệt tương ứng. Lần bật đầu sau lệnh điều khiển tay hoặc lệnh AUTO thử tay chờ ít nhất 10 giây từ lần phát đó. Các lần bật/tắt trong AUTO đếm qua cửa tiếp tục dùng khoảng chờ đã cài.

Khi bật **Tắt điều hòa khi phòng trống**, bộ đếm phải xác nhận 0 người, cửa phải trống và radar phải xác nhận khu vực trống trong thời gian đã đặt. Mặc định là 5 phút. Radar báo có người hoặc mất tín hiệu sẽ đặt lại bộ đếm thời gian.

ESP32 nhớ trạng thái AUTO sau khi người dùng bật. Khi khởi động lại, với nền A/B đã lưu và radar báo trống, thiết bị chờ 20 giây ổn định để xác nhận số ban đầu là 0. Nếu có người trong phòng hoặc từng mất dữ liệu trong lúc đếm, hãy xác nhận số người thực tế. Hồ sơ dùng lệnh đảo trạng thái có thể cần đồng bộ bật/tắt trước. Điều khiển tay dừng AUTO. Lấy lại nền khi dời cảm biến và để từng người qua cửa lần lượt.

## Thử bằng tay

Số thử bắt đầu từ 0 khi cả hai mắt trống. Giữ tay cách mỗi mặt cảm biến từ 2 cm đến dưới 10 cm khoảng ⅓ giây. A rồi B cộng một người, B rồi A trừ một. ESP32 giữ lượt qua các khoảng mất ECHO đến 450 ms và chốt lượt sau khi cả hai mắt đo lại được và xác nhận trống. Nếu mất ECHO lâu hơn, xác nhận lại số người thử khi cửa trống.

Bật điều hòa trước khi bật AUTO thử. AUTO thử chỉ gửi lệnh chỉnh nhiệt độ, chờ số đếm ổn định 2 giây và cách nhau ít nhất 5 giây giữa các lệnh. Chọn **Thoát thử bằng tay** khi xong và xác nhận lại số người thực tế. Chế độ thử tắt khi ESP32 khởi động lại.

## Kịch bản quay demo cho thầy

**Chuẩn bị trước khi quay.** Lấy nền khi vùng cửa trống. Để hai người ngồi trong phòng và xác nhận số ban đầu là 2. Chọn hồ sơ đã thử được với dàn lạnh, đặt điều hòa ở 27°C bằng Smart Room và chọn **Bật tự động**. Kiểm tra quy tắc mặc định 1–2 người đặt 27°C, 3–4 người đặt 26°C, từ 5 người đặt 25°C. Chờ ít nhất 3 phút từ lần phát IR trước khi quay lượt vào nếu vừa đặt 27°C.

1. **Mở đầu.** Quay hai mắt cảm biến, chỉ vị trí A ngoài cửa và B trong cửa. Chạy `CHAY_CHATBOT.cmd` và mở `http://127.0.0.1:8000/` trên máy tính, đăng nhập rồi quay bảng hiển thị 2 người, 27°C và AUTO đang bật.
2. **Một người vào.** Quay người thứ ba đi từ A qua B và rời vùng cửa. Quay màn hình báo **3 người**, **Lượt vào +1** và mục AUTO đang chờ ổn định. Lời nói gợi ý: “ESP32 chốt lượt khi hai vùng cửa đã trống. Ba người thuộc nhóm cài đặt 26 độ.”
3. **Điều hòa đổi nhiệt độ.** Với quy tắc mặc định, giữ ổn định khoảng 30 giây. Quay lúc web hiện 26°C và một dòng **AUTO · Đặt 26°C** trong **Lịch sử hoạt động**. Quay thêm tiếng bíp hoặc màn hình dàn lạnh nếu máy hiển thị nhiệt độ đặt. Dòng trên web xác nhận ESP32 đã phát IR; phản ứng dàn lạnh là phần kiểm tra trực tiếp.
4. **Một người ra.** Cho người vừa vào đi theo B → A. Quay web về 2 người và ghi **Lượt ra +1**. AUTO chờ số đếm ổn định và đủ 3 phút giữa hai lần phát IR theo mặc định rồi yêu cầu về 27°C. Có thể cắt đoạn chờ, giữ lại hình bộ đếm thời gian và sự kiện về 27°C để thể hiện đúng trình tự.

**Giải thích cuối video.** ESP32 tổ chức ba việc: nhận A/B để đếm, áp quy tắc AUTO, và phát lệnh IR theo hồ sơ điều hòa. Web đọc trạng thái và lịch sử từ ESP32. Khi mất tín hiệu hoặc số người chưa chắc chắn, AUTO chờ dữ liệu hợp lệ. Nếu bật tùy chọn tự tắt phòng trống, bộ đếm phải về 0, vùng cửa phải trống, radar cũng phải báo trống và giữ đủ thời gian đã cài.
