# Tự nạp bằng Arduino IDE

## Mở đúng bản

Bản hiện tại có [AUTO chạy trực tiếp trên ESP32 theo lượt qua cửa từ hai SR05](AUTO_SR05.md). Mục này hướng dẫn nạp sketch và giữ hồ sơ IR đã lưu.

Mở `D:\hoan datn\SmartIR_Multi_AC\SmartIR_Multi_AC.ino`. Giữ nguyên toàn bộ thư mục, đặc biệt `src\IRremoteESP8266` và `partitions.csv`. Bản cũ `D:\hoan datn\Funiki_IR_Learn_Replay` vẫn giữ nguyên để quay lại khi cần.

Thư viện IR được đóng kèm riêng trong `src`, dựa trên bản 2.9.0 đang cài và các sửa tương thích ESP32 của máy này. Không cần cài thêm IRremoteESP8266 toàn cục cho sketch mới. Không chép đè thư viện IR đang dùng bởi sketch cũ.

Để biên dịch, cài `Adafruit SSD1306`, `Adafruit GFX Library`, `Adafruit BusIO`, `DHT sensor library` của Adafruit và `Adafruit Unified Sensor`. Xem hướng dẫn đấu OLED GPIO41/42, DHT11 GPIO15 và LED báo IR GPIO7. [Sơ đồ nối dây](OLED_VA_LED_IR.md)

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

Nếu đang chạy bản web cũ hoặc dùng chế độ thử USB, bấm **Ngắt USB để nạp** trong tab **Đếm người**. Có thể dùng **NAP_FIRMWARE.cmd** để biên dịch và nạp bằng Arduino CLI. Mặc định công cụ dùng COM9. Đổi cổng bằng `powershell -File .\NAP_FIRMWARE.ps1 -Port COMx`.

## Bật kết nối AC Chat qua Wi-Fi

Trước khi nạp, chép `chat_wifi.example.h` thành `chat_wifi_private.h` trong cùng thư mục. Điền SSID, mật khẩu Wi-Fi và khóa API riêng ít nhất 16 ký tự ASCII, không có khoảng trắng. Chọn cùng mạng nội bộ với máy tính chạy AC Chat.

Sau nạp, tìm IPv4 của ESP32 trong danh sách thiết bị trên router. Trên AC Chat nhập `http://IP_CỦA_ESP32:8080` cùng khóa API. Khi trang kết nối, mở **Hồ sơ điều hòa** để khởi tạo vùng lưu nếu cần, chọn hồ sơ hoặc thiết lập máy mới. Khi cần chẩn đoán IP, dòng `[CHAT]` trong Serial Monitor hiển thị địa chỉ API.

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
