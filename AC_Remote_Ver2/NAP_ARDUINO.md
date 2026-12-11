# Tự nạp bằng Arduino IDE

## Mở đúng bản

Bản hiện tại có [AUTO chạy trực tiếp trên ESP32 theo lượt qua cửa từ hai SR05](AUTO_SR05.md). Mục này hướng dẫn nạp sketch và giữ hồ sơ IR đã lưu.

Mở `D:\hoan datn\AC_Remote_Ver2\AC_Remote_Ver2.ino`. Sketch này chạy cảm biến, điều khiển IR và API cho web Smart Room trên máy tính. Giữ nguyên toàn bộ thư mục, đặc biệt `src\IRremoteESP8266` và `partitions.csv`.

Thư viện IR được đóng kèm riêng trong `src`, dựa trên bản 2.9.0 đang cài và các sửa tương thích ESP32 của máy này. Không cần cài thêm IRremoteESP8266 toàn cục cho sketch mới. Không chép đè thư viện IR đang dùng bởi sketch cũ.

Để biên dịch, cài `Adafruit SSD1306`, `Adafruit GFX Library` và `Adafruit BusIO`. Xem hướng dẫn đấu OLED GPIO41/42, DHT11 GPIO15 và LED báo IR GPIO7. [Sơ đồ nối dây](OLED_VA_LED_IR.md)

LD2410C dùng nguồn 5 V, GND chung và TX nối GPIO1. Xem [cách lắp radar và dùng AUTO](../AC_Chat_Local/docs/CHAT_VA_TU_DONG_THEO_SO_NGUOI.md).

## Cài đặt bo đã dùng để biên dịch

| Mục | Giá trị |
|---|---|
| Boards Manager | `esp32 by Espressif Systems`, bản đã kiểm tra 3.3.12 |
| Board | ESP32S3 Dev Module |
| USB Mode | Hardware CDC and JTAG |
| USB CDC On Boot | Enabled |
| CPU Frequency | 240 MHz |
| Flash Size | 4 MB |
| Partition Scheme | No OTA / 2MB APP / FFat (mã `noota_ffat`) |
| PSRAM | Disabled trong cấu hình kiểm tra |
| Port | Chọn đúng cổng ESP; trước đây là COM9, có thể đổi khi cắm lại |
| Erase All Flash Before Sketch Upload | Disabled để giữ hồ sơ khi cập nhật cùng bảng phân vùng |

`partitions.csv` của sketch dành cho flash 4MB, có vùng ứng dụng 2MB và FFat 0x1e0000 byte. Không chọn một bo/phân vùng nhỏ hơn rồi giữ bảng này. Nạp sketch bình thường cùng phân vùng có thể giữ hồ sơ; xóa toàn flash, đổi phân vùng hoặc format FFat có thể mất hồ sơ.

Nhấn **Verify** trước, rồi **Upload**. Lần biên dịch đầu có thể mất vài phút vì sketch đóng kèm nhiều giao thức. Nếu không vào chế độ nạp, thực hiện thao tác BOOT/RESET theo bo đang dùng. Đóng chương trình khác đang giữ cổng Serial trước khi nạp.

## Khi nạp qua USB

Tắt adapter và mở JP1 nếu mạch dùng jumper này. Sau đó cắm cáp USB vào ESP32-S3 và chọn cổng COM thực tế trong Arduino IDE. Đóng Serial Monitor trước khi Upload.

Nếu đang chạy bản web cũ hoặc dùng chế độ thử USB, bấm **Ngắt USB để nạp** trong tab **Đếm người**. Có thể dùng **NAP_FIRMWARE.cmd** để biên dịch và nạp bằng Arduino CLI. Chỉ định cổng thực tế, ví dụ `NAP_FIRMWARE.cmd -Port COM10`.

## Kết nối Wi-Fi và mở Smart Room

1. Trước khi nạp, kiểm tra `SMARTIR_WIFI_SSID`, `SMARTIR_WIFI_PASSWORD` và `SMARTIR_CHAT_KEY` trong `chat_wifi_private.h`. ESP32 dùng Wi-Fi 2,4 GHz. Khi đổi mạng, cập nhật file cấu hình rồi nạp lại với cùng bảng phân vùng.
2. Chạy [CHAY_CHATBOT.cmd](../AC_Chat_Local/CHAY_CHATBOT.cmd) trên máy tính. Mở [127.0.0.1:8000](http://127.0.0.1:8000/). Điện thoại dùng địa chỉ HTTPS cổng 8002 in trong cửa sổ chạy web. Đăng nhập bằng tài khoản Smart Room được tạo trên bản máy tính. [Hướng dẫn dùng điện thoại](../AC_Chat_Local/docs/KET_NOI_DIEN_THOAI_VA_WIFI.md)
3. Xem IP ESP32 trên OLED hoặc dòng `[CHAT]` trong Serial Monitor. Trong **Thiết lập kết nối**, chọn thiết bị thật và nhập IP ESP32 kèm `:8080`. Khóa API phải trùng với khóa trong firmware.

### Trình diễn với điểm phát điện thoại

1. Bật điểm phát ở **2,4 GHz**. Trên iPhone, bật **Tăng tối đa khả năng tương thích** nếu có. Trên Android, chọn **2,4 GHz** và **WPA2** nếu có các tùy chọn này. Tên và mật khẩu điểm phát phải khớp `chat_wifi_private.h`. Cho laptop vào cùng điểm phát, sau đó khởi động lại ESP32.
2. Nếu OLED hiện IP của ESP32, nhập `http://IP_TREN_OLED:8080` ở **Thiết lập kết nối** trong Smart Room trên laptop.
3. Nếu ESP32 chưa có IP sau khoảng 15 giây, bo phát Wi-Fi **SmartRoom-Demo**. Cho laptop kết nối mạng này bằng mật khẩu trên OLED và giữ kết nối nếu Windows báo không có Internet. Mật khẩu được tạo lại mỗi lần khởi động bo. OLED quay lại hiển thị mật khẩu định kỳ.
4. Mở Smart Room trên laptop tại [127.0.0.1:8000](http://127.0.0.1:8000/). Trong **Thiết lập kết nối**, nhập `http://192.168.4.1:8080` và giữ khóa API cũ nếu đã lưu. Cách này dùng mạng nội bộ, có thể trình diễn điều khiển và xem cảm biến khi không có modem hay Internet. Muốn chuyển lại sang điểm phát điện thoại, bật điểm phát ở 2,4 GHz rồi khởi động lại ESP32.

Nếu OLED hiện IP nhưng laptop vẫn không liên lạc được với ESP32 qua điểm phát điện thoại, tắt điểm phát và khởi động lại bo để chuyển sang **SmartRoom-Demo**.

## Kiểm tra qua Serial

Mở Serial Monitor: **115200**, **Newline**. Gõ:

```text
status
```

Nếu lần đầu báo bộ nhớ chưa sẵn sàng:

```text
storage init CONFIRM
```

Khi FFat chưa mở được, lệnh này format riêng phân vùng FFat; cần chấp nhận mất dữ liệu cũ trong phân vùng đó trước khi dùng. Nó không format nếu FFat đã mở thành công. Firmware không tự format khi khởi động.

Sau `STORAGE_READY`, làm theo `HUONG_DAN_NGUOI_DUNG.md`. Cách bắt đầu với mẫu Funiki cũ:

```text
profile import-funiki 0
status
```

Hai lệnh này không phát IR. Tự thử từng lệnh điều khiển sau khi đã hướng LED vào mắt nhận máy.

## Kiểm tra hai SR05

Đấu A và B theo [bảng chân và mạch chia áp ECHO](AUTO_SR05.md). Serial Monitor 115200 hiển thị `sr05_frame` với khoảng cách `a_mm` và `b_mm`. Nếu một số đo là `0`, kiểm tra nguồn 5 V, GND chung, TRIG, chia áp ECHO và mặt phản xạ cố định phía đối diện cảm biến.

## Chạy bằng adapter 5 V và Wi-Fi

Rút cáp USB, đóng lại JP1 nếu có, rồi bật adapter 5 V. Nhánh 5 V cấp chân 5V của bo ESP32-S3, hai SR05, LD2410C và mạch phát IR. Nhánh 3,3 V cấp KY-022, OLED và DHT11 loại hỗ trợ nguồn 3,3 V. Dùng GND chung.

Chạy `AC_Chat_Local/CHAY_CHATBOT.cmd` trên máy tính. Sau khi cấu hình IP và khóa API của ESP32, tab **Đếm người** nhận hai số đo A/B và LD2410C qua Wi-Fi. Kiểm tra A/B trước khi lấy nền và đối chiếu lượt vào/ra.

## Tái tạo kiểm tra bằng CLI

Đã dùng Arduino CLI 1.2.0 với FQBN:

```text
esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,CPUFreq=240,FlashSize=4M,PartitionScheme=noota_ffat,PSRAM=disabled
```

Các tệp `tests/run_core.ps1` và `tests/run_protocol.ps1` chạy kiểm thử phần mềm trên PC bằng Python và `ziglang`. Chúng không nạp bo và không phát IR thật.
