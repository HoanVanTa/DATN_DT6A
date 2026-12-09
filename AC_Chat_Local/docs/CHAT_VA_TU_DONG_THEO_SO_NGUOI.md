# Đếm qua cửa, radar LD2410C và AUTO điều hòa

ESP32-S3 đếm lượt từ hai SR05 và đọc radar LD2410C. Máy tính mở `http://127.0.0.1:8000` và đọc kết quả từ `http://IP_ESP32:8080` qua Wi-Fi. COM9 là cổng USB trên Windows, dùng khi nạp hoặc chẩn đoán bo.

Nạp `SmartIR_Multi_AC/SmartIR_Multi_AC.ino` theo [hướng dẫn nạp và chuyển nguồn](../../SmartIR_Multi_AC/NAP_ARDUINO.md). Rút USB, cấp adapter và chạy `CHAY_CHATBOT.cmd`. Chọn **Kết nối ESP32-S3 thật** và nhập IP của bo cùng khóa API. Nếu IP đổi sau khi khởi động, xem IP hiện tại trong danh sách thiết bị trên router. Khi dùng USB, có thể đọc IP bằng lệnh `network` trong Serial Monitor.

## Nối dây và đặt cảm biến

| Chân trên LD2410C | Điểm nối |
| --- | --- |
| `VCC` | Nguồn **5 V**, đủ cấp thêm trên 200 mA cho radar |
| `GND` | GND chung với ESP32-S3 |
| `TX` | **GPIO1 / IO1** trên ESP32-S3, đầu vào UART1. Bo V4 dùng lỗ **Y04 (C18/R4)**. |

Đọc chữ in trên module trước khi nối. Firmware đọc UART 256000 baud, 8N1 qua dây TX của radar. Để `RX` và `OUT` hở. [Thông số và giao thức của Hi-Link](https://www.hlktech.com/en/Goods-239.html)

Gắn [hai SR05](../../SmartIR_Multi_AC/AUTO_SR05.md) tại cửa, A ở ngoài và B ở trong. Hướng radar vào khu vực có người ngồi và tránh quạt, rèm, luồng gió thổi vào cây hoặc hành lang ngoài cửa. Dùng **HLKRadarTools** để chỉnh tầm và độ nhạy theo phòng. Thử ở ghế gần nhất và xa nhất, rồi thử phòng trống với quạt hoặc điều hòa đang chạy. [Hướng dẫn lắp đặt của Hi-Link](https://www.hlktech.net/index.php?cateid=8&id=65)

## Các câu thử trong chat

- `cho tôi về nhiệt độ 22`
- `bạn chỉnh về 22 nhé`
- `tôi muốn điều hòa về 22 độ`
- `hiện có bao nhiêu người trong phòng?`
- `cảm biến đang hoạt động không?`
- `radar LD2410C đang thấy người không?`
- `thuật toán đếm người hoạt động thế nào?`
- `quy tắc tự động theo số người`
- `bật tự động theo số người` / `tắt tự động theo số người`

Chatbot xử lý offline theo ý định có giới hạn. Câu không rõ, phủ định, điều kiện, nhiều lệnh hoặc mức không được hồ sơ hỗ trợ không được tự chuyển thành lệnh IR. Câu hỏi cảm biến đọc dữ liệu hiện tại của cùng PeopleService. Nhiệt độ trong chat là nhiệt độ yêu cầu, không phải nhiệt độ phòng hay xác nhận điều hòa đã nhận IR.

## Quy tắc thử mặc định

| Số người ước lượng trong phòng | Nhiệt độ yêu cầu |
| --- | --- |
| 1–2 | 27°C |
| 3–4 | 26°C |
| Từ 5 | 25°C |
| 0 | Giữ nguyên; tùy chọn tự tắt sau 300 giây |

Đây là các mức đặt thử, có thể sửa theo phòng và mức thoải mái. Số người là một đầu vào để chọn mức làm mát.

Nhóm số đếm phải ổn định 30 giây trước khi tác động. Hai lệnh tự động cách nhau ít nhất 180 giây. Nếu mức yêu cầu đã đúng, không phát lại. Không tự thử lại khi kết quả gửi có thể chưa chắc chắn.

## Thiết lập số người trong phòng

1. Trong tab **Đếm người**, chờ **Đã kết nối Wi-Fi** và hai ô A/B có khoảng cách. Để cửa trống rồi bấm **Lấy nền trống**.
2. Khi cửa trống, nhập số người thực tế trong phòng, tích xác nhận và bấm **Xác nhận số ban đầu**.
3. Đi từng người qua hai vùng. Đối chiếu A → B tăng 1, B → A giảm 1, bước vào một vùng rồi quay đầu giữ nguyên.
4. Kiểm tra dòng **LD2410C** trong thẻ **Trong phòng**. Chỉnh quy tắc rồi bấm **Bật tự động**. Khi có người, lệnh đặt nhiệt độ có thể yêu cầu bật làm mát.

## Kết hợp hai cảm biến

- **SR05 A/B** báo chắn khi đo từ 3 đến 12 cm tính từ mặt cảm biến trong hai mẫu liên tiếp. ESP32 ghi lượt theo thứ tự đi qua A và B, sau khi cửa trống lại. Mất số đo khi có lượt đi qua hoặc không rõ hướng có thể buộc xác nhận lại số người.
- **LD2410C** xác nhận có người qua chuyển động hoặc vi chuyển động. Firmware yêu cầu nhiều bản tin UART riêng và 0,6 giây tín hiệu hiện diện hoặc 5 giây tín hiệu trống liên tục. Các khoảng này cộng thêm vào độ trễ cấu hình trên radar. Mất tín hiệu quá 450 ms làm kết quả radar trở về chưa rõ. Hai chỉ số chuyển động và vi chuyển động là loại tín hiệu hiện diện do radar báo. [Giao thức và thông số Hi-Link](https://www.hlktech.com/en/Goods-239.html)
- **AUTO trên ESP32** dùng số đếm qua cửa khi cả A và B đo hợp lệ, cửa đã trống và số đếm ổn định. Radar giúp đối chiếu trên web. Khi hiện **Cần đối chiếu**, kiểm tra vùng phủ radar và xác nhận lại số người thực tế.

Khi Wi-Fi mất, ESP32 tiếp tục đếm và web tạm báo mất dữ liệu. Khi mạng trở lại, web đọc số đếm mới nhất từ bo. Nếu ESP32 mất nguồn, nền đã lưu được nạp lại, còn số người cần xác nhận lại. Lấy nền mới sau khi dời cảm biến.

Để thử nguồn riêng, rút USB và cấp adapter theo sơ đồ bo. Sau khi web báo **Đã kết nối Wi-Fi**, xác nhận số người ban đầu rồi thử một lượt vào và một lượt ra. Tiếp theo ngắt kết nối Wi-Fi của máy tính, cho một người đi qua cửa khi ESP32 vẫn cấp nguồn, rồi kết nối lại và đối chiếu số đếm. Kiểm tra riêng radar với một người ngồi yên và phòng trống.

Repo ESP32S3Cam của MinhQuan7 gọi `presenceDetected()` sau khi đọc UART. Radar quyết định trạng thái mục tiêu và tín hiệu này kích hoạt camera để hiển thị hình ảnh. Repo xác nhận có người sau 80 ms và xác nhận vắng sau 15 giây. Phần chẩn đoán của dự án này cũng hiển thị riêng khoảng cách và năng lượng tín hiệu chuyển động, vi chuyển động để bạn chỉnh tầm theo phòng. Dùng giá trị năng lượng để so sánh tín hiệu khi ngồi yên với tín hiệu từ quạt hoặc rèm, rồi chỉnh độ nhạy trong HLKRadarTools. [Mã phát hiện hiện diện của MinhQuan7](https://github.com/MinhQuan7/ESP32S3Cam_LD2410_OV5640/blob/1e476fc87b04f2213c2afa6ca5caf368c374480e/ESP32S3Cam_LD2410_OV5640.ino#L80-L172) · [Ngưỡng xác nhận trong repo](https://github.com/MinhQuan7/ESP32S3Cam_LD2410_OV5640/blob/1e476fc87b04f2213c2afa6ca5caf368c374480e/config.h#L85-L90)

## Nhật ký và ưu tiên thủ công

Các thay đổi chính sách, nguyên nhân chờ/dừng và lần tự chỉnh được ghi vào lịch sử SQLite. Xuất CSV trong mục **Tự động theo số người** để đối chiếu với các lượt đi và mức nhiệt đã yêu cầu.

Gửi lệnh điều khiển thủ công hoặc đổi thiết bị/hồ sơ sẽ tắt tự động. Thay đổi phiên bo hoặc lỗi gửi cũng dừng tự động. Sau khi kiểm tra, người dùng tự bật lại. Ngưỡng được lưu trong `data/automation.json`; trạng thái bật không được lưu, nên khởi động web luôn tắt tự động.

Sau cập nhật Python cần chạy lại `CHAY_CHATBOT.cmd` rồi Ctrl+F5 trang web. Việc thử câu điều khiển với ESP thật có thể phát IR; bộ kiểm thử dự án dùng thiết bị và khung cảm biến tổng hợp.
