# AC Chat Local — chatbot điều khiển điều hòa qua ESP32-S3

Bản độc lập cho đồ án tốt nghiệp. Máy tính chạy giao diện chat và bộ hiểu lệnh
tiếng Việt theo quy tắc; ESP32-S3 nhận JSON qua Wi-Fi rồi phát IR đã học từ
remote gốc. Không cần Internet, API AI, MQTT broker hay dịch vụ trả phí khi chạy.

[Ảnh giao diện mô phỏng](docs/chat-preview.jpg) · [Kết quả kiểm tra](docs/KIEM_TRA.md)

```text
Trình duyệt trên máy tính
        │ HTTP localhost:8000
        ▼
Python app.py (hiểu lệnh + nhật ký phiên)
        │ HTTP JSON qua Wi-Fi LAN, cổng 80, X-AC-Key
        ▼
ESP32-S3 (học/lưu/phát mã IR)
        │ IR, mặc định 38 kHz
        ▼
Điều hòa
```

## 1. Chạy thử ngay trên máy tính này

Mở `CHAY_CHATBOT.cmd` hoặc chạy PowerShell:

```powershell
cd 'D:\hoan datn\AC_Chat_Local'
python app.py
```

Mở **http://127.0.0.1:8000**. Mặc định là **MÔ PHỎNG**, không phát IR hay gửi lệnh
đến bo thật. Python 3.10 trở lên; chỉ dùng thư viện chuẩn, không cần `pip install`.
Giữ tiến trình Python chạy khi dùng; Ctrl+C để dừng. Nếu cổng bận, dùng
`python app.py --port 8001` rồi mở đúng cổng mới.

Phiên do Codex mở có thể chạy nền; để dừng đúng tiến trình của ứng dụng,
chạy `& '.\DUNG_CHATBOT.ps1'` từ PowerShell trong thư mục dự án.

| Câu nhập | Ý nghĩa |
| --- | --- |
| `bật điều hòa` | Phát mã COOL ở nhiệt độ yêu cầu gần nhất; mặc định 26°C nếu chưa biết |
| `tắt điều hòa` | Phát mã OFF đã học |
| `đặt 26 độ` / `bật điều hòa 26 độ` | Bật / đặt COOL 26°C, quạt AUTO theo mã đã học |
| `tăng 1 độ` / `giảm 2 độ` | Điều chỉnh từ mốc nhiệt độ yêu cầu đã biết |
| `trạng thái` | Đọc trạng thái bộ điều khiển |
| `học 26 độ` | Chờ học mã COOL 26°C từ remote gốc |
| `học tắt` | Chờ học mã OFF từ remote gốc |
| `hủy học` | Dừng chờ học remote |
| `trợ giúp` | Hiện các câu lệnh |

Nhận cả tiếng Việt không dấu. Một câu một lệnh. Nhiệt độ là số nguyên 16–30°C;
mỗi lần tăng/giảm 1–5°C. Câu không rõ hoặc có phủ định không phát lệnh.
Đây là chatbot hiểu lệnh theo quy tắc, chưa phải chatbot AI hội thoại tự do.

## 2. Phần cứng bản độc lập

| Phần | Nối ESP32-S3 |
| --- | --- |
| Module thu IR 38 kHz tương thích 3.3 V: OUT | GPIO4 |
| Module thu: VCC / GND | 3V3 / GND; kiểm tra chân của đúng module |
| LED IR qua transistor: tín hiệu điều khiển | GPIO5 qua điện trở base khoảng 1 kΩ tới S8050 |
| Emitter S8050 | GND chung |
| Collector S8050 | Cathode LED IR |
| Anode LED IR | Nguồn 5 V qua điện trở hạn dòng, ví dụ 100 Ω để bắt đầu thử khoảng vài chục mA |

Kiểm tra pinout transistor thực tế. Điện trở LED phải chọn theo nguồn, Vf và dòng
cho phép của LED đang dùng. GPIO điều khiển base, không cấp dòng trực tiếp cho
LED IR công suất. Tất cả chung GND; không đưa tín hiệu 5 V vào GPIO ESP32.
Bo kết nối router Wi-Fi **2.4 GHz**; máy tính có thể dùng Wi-Fi hoặc Ethernet
cùng LAN. Không cần nối ESP32 vào mạch điện lưới của điều hòa.

GPIO4/5 là mặc định của bản độc lập; có thể đổi trong `config.h` theo bo thực tế.
Không ghi đè firmware đồ án cũ nếu còn cần dùng nó; giữ bản sao firmware đó.

## 3. Cấu hình và nạp firmware

1. Mở `firmware/AC_Chat_S3/AC_Chat_S3.ino` trong Arduino IDE.
2. Cài board **esp32 by Espressif Systems**, chọn **ESP32S3 Dev Module** và COM đúng.
   Chọn dung lượng flash đúng bo (tối thiểu 4 MB). Nếu dùng cổng USB native của S3,
   bật **USB CDC On Boot** để xem Serial. Cổng USB qua chip USB–UART dùng UART như thường.
3. Cài thư viện **ArduinoJson 7.4.3**. Phần RAW của **IRremoteESP8266 2.9.0** đã được
   gói sẵn trong `src/ir`, giữ nguyên mã và giấy phép gốc; không cần cài thêm IRremote.
4. Sao chép `config.example.h` thành `config.h` trong cùng thư mục. Điền SSID,
   mật khẩu Wi-Fi và API key riêng. Tạo key trên máy tính:

   ```powershell
   python -c "import secrets; print(secrets.token_hex(16))"
   ```

5. Nạp bo, mở Serial Monitor **115200 baud**, đọc dòng `AC Chat IP: http://...`.
   Nếu không có IP, kiểm tra SSID, mật khẩu và mạng 2.4 GHz. Serial không in mật khẩu/key.
6. Trong chatbot, mở **Kết nối thiết bị**, chọn **Kết nối ESP32-S3 thật**, nhập
   địa chỉ IP trên Serial và cùng API key. Bấm **Lưu và kiểm tra kết nối**.

Chỉ điền key trong `config.h` và giao diện local; không đưa key vào báo cáo/repo.
File `data/config.json` lưu cấu hình trên máy tính để lần sau dùng tiếp.
Đây là ứng dụng cho LAN tin cậy; không mở cổng ESP32 ra Internet.

## 4. Học remote và thử điều hòa thật

1. Nhập **học 26 độ**. Chỉ bấm remote sau khi chatbot báo ESP32 đang chờ.
2. Trên remote gốc, chọn **COOL, 26°C, quạt AUTO**. Chĩa remote vào mắt thu GPIO4,
   bấm để phát **toàn bộ trạng thái** đó trong vòng 20 giây. Tránh ánh nắng/mắt thu bão hòa.
3. Đợi giao diện báo **Đã lưu mã 26°C**. “Đang chờ” chưa phải học thành công.
4. Nhập **học tắt**, rồi bấm OFF trên remote. Phải là mã OFF xác định;
   nếu remote chỉ phát mã toggle ON/OFF, cần driver riêng trước khi dùng tự động.
5. Chĩa LED phát ESP32 vào điều hòa, nhập **đặt 26 độ**, kiểm tra tiếng bíp và trạng thái máy.
6. Học thêm **học 25 độ**, **học 27 độ**… trước khi dùng tăng/giảm đến các mức đó.

Mã RAW lưu trong flash NVS, giữ sau mất nguồn. Trạng thái yêu cầu bật/tắt và
nhiệt độ để **chưa biết** sau reboot; nhập nhiệt độ tuyệt đối để thiết lập lại.
Giữ file `partitions.csv` cùng sketch: bản độc lập dành 256 KB NVS cho các mã RAW,
dùng flash tối thiểu 4 MB và chưa có OTA. Không dùng lại bảng phân vùng 20 KB NVS
vì có thể không đủ chỗ khi học nhiều khung điều hòa dài.
Mặc định RAW dùng sóng mang 38 kHz. Chưa xác định model điều hòa nên **chưa bảo đảm
tương thích với mọi remote**, đặc biệt mã nhiều phần, sóng mang khác hoặc mã toggle.
Nếu học timeout/tràn bộ đệm, không báo thành công. Bản này chưa hỗ trợ đổi tốc độ
quạt, sưởi, AUTO theo số người, hẹn giờ hay nhận giọng nói.

Không tự suy ra nhiệt độ phòng. Số °C trên màn hình là **nhiệt độ yêu cầu**, không
phải số đo cảm biến. ESP32 xác nhận **đã phát IR** không chứng minh điều hòa đã
nhận được; remote vật lý có thể làm trạng thái máy khác trạng thái yêu cầu trên web.

## 5. Giao thức để trình bày trong đồ án

Tất cả request tới bo có header `X-AC-Key`. `GET /api/status` trả firmware,
`boot_id`, trạng thái và các mã đã học. `POST /api/command`:

```json
{
  "action": "temperature",
  "value": 26,
  "request_id": "chat-unique-id",
  "boot_id": "lay-tu-api-status"
}
```

Các action: `power` (boolean), `temperature` (16–30), `adjust_temperature`
(−5…−1 hoặc 1…5), `learn` (`off` / `cool_16`…`cool_30`), `cancel_learn`.
Kết quả `sent` / `learning` / `cancelled` cùng request_id/boot_id. Học xong
xem `state.last_learn_ok`. Lỗi trả HTTP 4xx/5xx và `message`.

Firmware giữ 8 kết quả gần nhất chống phát lặp theo request_id trong một lần boot;
không bảo đảm chống trùng sau reboot hoặc sau khi kết quả đã bị thay thế.
Máy tính không tự retry lệnh khi mất phản hồi. Khoảng cách phát IR tối thiểu 1.5 giây.
Nhật ký tối đa 200 lệnh trong RAM của tiến trình; bấm **Xuất nhật ký phiên** để tải JSON
trước khi tắt. Thời gian nhật ký theo UTC+7. Nội dung chat mất khi tải lại trang.

## 6. Kiểm tra phần mềm

```powershell
python -X utf8 -m unittest discover -s tests -v
node --check web/app.js
# Sau khi build firmware ra thu muc .build:
python tests/check_firmware.py .build
```

Test HTTP dùng thiết bị giả lập trên loopback; kiểm tra hiểu lệnh, giới hạn,
phủ định, chống gửi lặp ở máy tính, lỗi key, mất kết nối và reboot/correlation.
Build thành công không thay thế kiểm tra Wi-Fi/IR với điều hòa thật.

Tham khảo API chính thức: [Espressif WebServer](https://github.com/espressif/arduino-esp32/tree/master/libraries/WebServer),
[IRremoteESP8266 IRrecvDumpV2](https://github.com/crankyoldgit/IRremoteESP8266/tree/master/examples/IRrecvDumpV2),
[ArduinoJson deserializeJson](https://arduinojson.org/v7/api/json/deserializejson/).
