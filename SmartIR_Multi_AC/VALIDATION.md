# Kiểm tra bản đa hồ sơ

Kết quả cuối và SHA-256 bản build được ghi thêm tại `D:\hoan datn\SmartIR_Multi_AC_Review_20261103\verification.json`.

## Kiểm thử phần mềm

`tests/run_core.ps1` kiểm tra:

- Wizard giải mã và RAW, thứ tự các bước, sai nhiệt độ/quạt/nguồn/giao thức, lặp do giữ nút, timeout kể cả millis tràn và hủy.
- Giữ nhiệt độ khi đổi quạt, giữ quạt/thuộc tính khi đổi nhiệt độ, giới hạn 17–30 hoặc giới hạn riêng, yêu cầu đồng bộ nguồn trước giao thức đổi trạng thái.
- Từ chối RAW chưa khai báo sóng mang hoặc tổ hợp chưa học.
- Mất dữ liệu khi ghi ở các ranh giới header/payload mô phỏng, CRC sai ở bản mới và quay về bản hợp lệ cũ.
- Tìm không remote phải được yêu cầu thử và chờ phản hồi; retry phải xác nhận máy tắt lại; không tự phát khi đổi ứng viên; dừng khi khớp/hết danh mục.
- ID catalog không trùng, mã model đã khai báo khớp đúng ứng viên, chọn cả hãng không bị nhầm với ID, ứng viên thiếu encoder chung bị loại; thử đủ model ở mặc định trước khi đổi tần số.

`tests/run_protocol.ps1` kiểm tra encoder/decoder thật của thư viện trên PC:

- COOLIX, DAIKIN, PANASONIC_AC, GREE, TOSHIBA_AC, LG: tạo sóng mô phỏng bằng encoder, decoder đọc lại, đưa vào wizard hoàn tất chuỗi ON/tăng/giảm/OFF.
- 56 tổ hợp Funiki: 14 nhiệt độ × 4 mức quạt; giải mã lại đúng giá trị COOLIX, sinh waveform tại chỗ cho kết quả giống bộ đệm riêng.
- Ghi đè carrier/duty đúng phạm vi, xóa ghi đè trả về mặc định, không ép tần số Panasonic về 38 kHz.
- Toshiba model A/B được giữ xuyên qua IRac và bộ giải mã.
- `tests/run_protocol.ps1 -AllCatalog` bật toàn bộ giao thức như firmware mặc định: thêm vòng học HAIER_AC176, kiểm tra giao thức/model B sau giải mã, chạy qua các hàm IRac cho ON/nhiệt độ/quạt/OFF của 60 mẫu có encoder chung. Hai mục chỉ học không vào lượt thử mất remote. Kết quả này kiểm tra việc gọi encoder trên PC, chưa xác nhận mã tương thích trên máy thật.

Đây là kiểm tra chức năng phần mềm, không phải phép đo tín hiệu tại chân GPIO/LED hoặc xác nhận của điều hòa thật.

## Biên dịch bo

Arduino CLI 1.2.0, esp32 core 3.3.12, ESP32S3 Dev Module, flash 4MB, ứng dụng 2MB/FFat, CDC bật, CPU 240MHz, PSRAM disabled. Compile đầy đủ sketch, thư viện riêng, core và link. Xem log và số byte cuối trong thư mục review.

## Chưa xác nhận trên phần cứng của bản mới

- Chưa nạp bản đa hồ sơ và chưa gửi IR từ bản này.
- Chưa xác nhận từng ứng viên trên model thực; không gắn nhãn tương thích chỉ vì biên dịch thành công.
- Chưa thử nguồn bị cắt vật lý trong lúc FAT đang ghi; hai bản ghi và CRC không phải bằng chứng filesystem luôn phục hồi ở mọi tình huống.
- Chưa đo carrier/duty bằng thiết bị đo quang/oscilloscope.
- Wi-Fi, API chatbot và OLED chưa tích hợp nên chưa thể kiểm tra chúng trong firmware này.

Sau khi tự nạp, dùng mẫu Funiki trước để thử từng lệnh và `verify` theo quan sát. Thêm mỗi model khác thành một hồ sơ riêng; ghi lại model dàn lạnh, remote, nguồn/mạch phát và kết quả từng chức năng để làm bảng thực nghiệm đồ án.

## Sửa lỗi cổng USB khi nạp ngày 09/11/2026

Log người dùng biên dịch thành công nhưng nạp thất bại vì web Đếm người đang giữ COM9. Bản sửa nằm ở quản lý kết nối trên PC và quy trình nạp, không đổi logic IR/cảm biến trong firmware.

- `People_Count_Local/people_server.py`: ngắt USB chờ thao tác mở/đóng cổng, loại bỏ dữ liệu/lỗi của phiên cũ khi kết nối lại cùng COM. Thông báo ngắt cho biết đã có thể nạp firmware.
- Web có nút **Ngắt USB để nạp**, giải thích rằng đóng tab không đóng cổng COM.
- `NAP_FIRMWARE.cmd` / `.ps1`: biên dịch trước, yêu cầu web nhả USB, kiểm tra xác nhận rồi mới nạp. Không tự nối lại USB sau khi nạp.
- 14 kiểm thử thuật toán/vòng đời Serial, 13 kiểm thử tích hợp dịch vụ và 10 kiểm thử helper đạt. Kiểm tra giao diện desktop/mobile và thử nhả cổng rồi mở lại ngay trên bo thật đạt.
- Build mới: mã 1.319.401 byte (62%), biến toàn cục 150.456 byte (45%). Nạp COM9 thành công, esptool xác minh hash đạt.
- Đã sao lưu phân vùng/NVS và FFat. Bảng phân vùng khớp; SHA-256 của toàn bộ FFat trước/sau nạp giống nhau. Hồ sơ `12`, slot 0, generation 1 vẫn còn và đã được chọn lại, không phát IR.
- Sau nạp, web kết nối `http://192.168.15.102:8080`; Đếm người nhận khung từ COM9. Chưa lấy nền hay thử điều khiển điều hòa thật trong lượt kiểm tra này.

Nhật ký, ảnh kiểm tra và bằng chứng tại `D:\hoan datn\IR_Upload_Fix_20261109`. Phiên web cũ được giữ chạy; cần khởi động lại chatbot để nạp phần quản lý vòng đời Serial mới vào tiến trình chính. Helper nạp đã được thử thành công với API ngắt USB hiện có.

## Tắt LED RGB khi khởi động, ngày 09/11/2026

`SmartIR_Multi_AC.ino` gửi màu đen cho `RGB_BUILTIN` ngay đầu `setup()`, sau đó giữ `PIN_RGB_LED` LOW và trả bus RMT qua `pinMode`. Variant ESP32S3 đang chọn dùng GPIO48. Các lời gọi khởi động và vòng lặp IR/Wi-Fi/VL53L8CX được giữ nguyên.

Biên dịch đầy đủ đạt: mã 1.319.437 byte (62%), biến toàn cục 150.456 byte (45%). Log và dấu kiểm tra tại `D:\hoan datn\IR_RGB_Off_20261109`. Không nạp xuống bo trong lượt này; cần người dùng Upload và quan sát LED thực tế. Hướng dẫn tự nạp và mở localhost ở `BAT_DAU_NAP_VA_MO_WEB.md`.
