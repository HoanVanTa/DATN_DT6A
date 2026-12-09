# Dùng AC Chat với SmartIR Multi-AC

Web **Smart Room** gộp điều khiển điều hòa, chatbot, đếm người bằng hai SR05 và radar LD2410C tại
`http://127.0.0.1:8000`. Chạy **CHAY_CHATBOT.cmd** hoặc `python app.py --port 8000`.
Chương trình dùng lại môi trường Python trong `People_Count_Local/.venv` khi cần.
Máy chủ Python phục vụ giao diện, điều khiển điều hòa và đọc kết quả đếm từ ESP32-S3 qua Wi-Fi.

Thẻ **Giám sát kết nối** hiển thị số khung đã nhận, lỗi truy vấn Wi-Fi, thời gian phản hồi API cảm biến và tuổi số đo mới nhất. **Lịch sử tự động** lưu các lệnh AUTO mà web nhận được xác nhận phát IR, cùng thời điểm web ghi nhận. Có thể tải CSV để đối chiếu. Xác nhận phát IR đến từ ESP32. Điều hòa không gửi phản hồi trong luồng này.

Trang tổng quan hiển thị trạng thái hai thiết bị. Mục **Điều khiển điều hòa** dùng
luồng hồ sơ/chatbot đã kiểm thử. Mục **Đếm người** nhận dữ liệu A/B qua Wi-Fi: A → B tính vào, B → A tính ra. Tab cũng báo trạng thái radar trong phòng. Xem [cách nối hai SR05 và bật AUTO](../SmartIR_Multi_AC/AUTO_SR05.md).

Mở trên điện thoại bằng tài khoản Smart Room qua HTTPS. Xem cách chuẩn bị chứng chỉ trước khi chạy **CHAY.cmd**. [Hướng dẫn kết nối điện thoại và đổi Wi-Fi](docs/KET_NOI_DIEN_THOAI_VA_WIFI.md).

Máy tính chạy chatbot Python. Trình duyệt gửi lệnh tiếng Việt đến máy tính, máy tính gọi ESP32 qua Wi-Fi và ESP32 phát hồng ngoại theo hồ sơ đang chọn.

1. Trong thư mục `SmartIR_Multi_AC`, chép `chat_wifi.example.h` thành `chat_wifi_private.h`. Đặt tên Wi-Fi, mật khẩu Wi-Fi và một khóa API ít nhất 16 ký tự ASCII. Mở `SmartIR_Multi_AC.ino` và nạp theo `NAP_ARDUINO.md`.
2. Cấp điện cho ESP32. Xem IPv4 của bo trong danh sách thiết bị trên router. Trong AC Chat, chọn **Kết nối ESP32-S3 thật**, nhập `http://IP_CỦA_ESP32:8080` và khóa API ở bước 1.
3. Mở **Hồ sơ điều hòa**. Nếu bộ nhớ mới, bấm khởi tạo. Chọn máy đã lưu, nhập mẫu Funiki hoặc bắt đầu thiết lập máy mới. Giao diện hỏi còn remote hay mất remote rồi đưa nút và hướng dẫn cho từng bước.
4. Gõ **bật điều hòa**, **tắt điều hòa**, **đặt 26 độ**, **tăng 1 độ**, **giảm 2 độ** hoặc **quạt vừa**. Số nhiệt độ trên trang là mức đã yêu cầu. Khi thử mã ON, chọn kết quả theo phản ứng thực tế của máy.

**Chạy bằng adapter 5 V.** Nạp bản SmartIR Multi-AC có API cảm biến Wi-Fi một lần.
Tách đường 5 V adapter vào ESP trước khi cắm USB để nạp. Sau khi nạp, rút USB và
đóng lại JP1 nếu mạch dùng jumper này, rồi bật adapter. Máy tính và ESP32 cùng
mạng nội bộ. Chạy `CHAY_CHATBOT.cmd` và mở `http://127.0.0.1:8000`.
Tab **Đếm người** nhận SR05 A/B và LD2410C từ IP và khóa đã lưu trong **Thiết lập
kết nối ESP32**. Nếu IP của bo đổi, xem IP mới trên router hoặc bằng lệnh `network` trong Serial Monitor rồi cập nhật
trong web. Dùng Serial Monitor 115200 khi cần thử riêng số đo A/B qua USB.

**Đăng nhập lần đầu.** Sau khi mở web trên máy tính, trang localhost hiển thị **Tạo tài khoản quản trị**. Chọn tên riêng và mật khẩu từ 15 ký tự. Sau khi đăng nhập, dùng mục **Tài khoản** để thêm người dùng, xem nhật ký bảo mật hoặc đăng xuất.

- **Chỉ xem** đọc trạng thái điều hòa và số người.
- **Điều khiển** gửi lệnh, quản lý hồ sơ, thiết lập bộ đếm và quy tắc AUTO.
- **Quản trị** còn có thể ghép ESP32, thêm tài khoản và xem nhật ký bảo mật.

Mật khẩu được băm bằng scrypt với salt riêng. Phiên web hết hạn sau tối đa 8 giờ và được hủy khi đăng xuất hoặc máy chủ khởi động lại. Các máy chủ localhost và LAN dùng chung danh sách tài khoản, mỗi máy chủ quản lý phiên riêng. Khi mở web trên điện thoại, dùng [hướng dẫn HTTPS](docs/KET_NOI_DIEN_THOAI_VA_WIFI.md).

Máy tính và chương trình Python phục vụ web. ESP32-S3 tiếp tục đếm và chạy AUTO khi đóng web. Các bước chọn hồ sơ, học remote, thử mã và điều khiển ở trên thực hiện trong web.

## Nhập lệnh điều khiển tự nhiên

Cập nhật 08/11: có nút chọn lệnh gần ý khi câu nhập chưa rõ; chỉ gửi sau khi chọn. Khi tạo hồ sơ mới, chọn được nhiệt độ bắt đầu học, mặc định 26°C. Xem [hướng dẫn mốc học và gợi ý lệnh](docs/GOI_Y_LENH_VA_MOC_HOC_20261108.md).

Cập nhật 07/11: nhận thêm “chỉnh về mức 28”, “chỉnh về nhiệt độ mức 28”, “giảm bớt hai độ”, “quạt về mức vừa”. Kiểm tra mức nhiệt/quạt và tổ hợp RAW theo đúng hồ sơ. Xem [cách xử lý từng remote và nền tảng đếm người](docs/LENH_CHAT_VA_HO_SO_REMOTE_20261107.md).

Nhận tiếng Việt có dấu/không dấu, số viết bằng chữ và các từ lịch sự như “giúp tôi”, “nhé”. Mỗi tin nhắn thực hiện một lệnh rõ ràng.

| Câu nhập | Cách xử lý |
| --- | --- |
| Chỉnh về nhiệt độ 18 / giảm xuống 18 độ / đưa máy lạnh về 18 | Đặt mục tiêu tuyệt đối 18°C, yêu cầu bật làm mát. Từ 26°C về 18°C chỉ gửi một yêu cầu; không phát tám lần giảm. |
| Từ 26 xuống 18 / đang ở 26 độ, muốn xuống 18 đi | Đặt thẳng 18°C. Số 26 trong câu là ngữ cảnh, không ghi đè trạng thái ESP32. |
| Giảm 2 độ / tăng một độ | Thay đổi từ mức nhiệt độ yêu cầu mà ESP32 đang giữ; mỗi lần 1–5°C. Nếu chưa biết mức đó, cần đặt nhiệt độ tuyệt đối trước. |
| Quạt auto / chỉnh quạt về tự động / quạt vừa | Chỉnh tốc độ quạt theo các mức hồ sơ hỗ trợ. |
| Bật điều hòa / tắt máy lạnh / trạng thái | Bật, tắt hoặc chỉ đọc trạng thái yêu cầu. |

Mức nhiệt tùy hồ sơ: SmartIR Multi-AC có giới hạn chung 17–30°C và có thể hẹp hơn theo giao thức/model. Hồ sơ native có thể tạo mức 18°C dù chu trình học chỉ lấy các mẫu 25/26/27°C; RAW chỉ phát lại đúng tổ hợp đã học. Thiết bị từ chối tổ hợp không có, chatbot không tự chuyển sang phát mã khác hay tự gửi lại khi chưa rõ kết quả.

Phản hồi đặt nhiệt độ cho biết mức yêu cầu trước/sau, ví dụ “26°C về 18°C”. Đây là nhiệt độ cài đặt, không phải nhiệt độ phòng hay xác nhận điều hòa đã nhận IR. Nếu dùng remote riêng làm thay đổi máy, nên đặt một mức tuyệt đối để điều khiển tiếp.

**Quạt Auto** đặt tốc độ quạt tự động theo hồ sơ. Dùng nút **Bật tự động** hoặc
gõ “bật tự động theo số người” để dùng bộ đếm và radar. Các câu phủ định, điều kiện,
hỏi chưa rõ hoặc nhiều lệnh cần được làm rõ trước khi gửi IR.

## Hướng dẫn ngay trong chat

Bên dưới ô nhập có nút **Tạo hồ sơ**, **Hướng dẫn cấu hình** và **Hướng dẫn sử dụng**. Trong **Hướng dẫn cấu hình**, chọn phần cần xem bằng nút, rồi bấm **Về bước đang làm** để quay lại câu hỏi hiện tại.

1. Khi mở chat, màn hình chào cho biết đã có hồ sơ hay chưa. Chọn **Tạo hồ sơ** để thêm máy, hoặc **Bắt đầu điều khiển** để dùng hồ sơ đã lưu. Nếu đang học dở, bạn có thể chọn **Tiếp tục học remote**.
2. Khi thêm máy, chọn hãng trên tem máy, đặt tên và chọn ô lưu. Model không bắt buộc: mở **Tìm model / mã remote** nếu biết mã để lọc trong đúng hãng. Nếu không thấy mã, giữ **Chọn theo hãng**. Chọn **Hãng khác / không có trong danh sách** hoặc **Chưa biết hãng** khi cần. Nếu bấm tạo khi phiên học trước chưa xong, bot hỏi **Tiếp tục học** hay **Tạo hồ sơ khác** trước khi dừng phiên cũ.
3. Bot hỏi còn remote dùng được hay không. Bấm **Có** hoặc **Không** dưới câu hỏi. Remote thay thế có thể dùng làm nguồn học sau khi đã thử điều khiển đúng máy. Bạn cũng có thể gõ câu trả lời ngắn.
4. Nếu chọn **Có**, bấm **Hướng dẫn chuẩn bị remote** hoặc **Cách đặt mắt thu** khi cần. Chuẩn bị COOL, quạt AUTO, 25°C rồi tắt bằng POWER trên remote và bấm **Remote đã sẵn sàng**. Ở mỗi bước, bấm đúng nút trên remote rồi chọn **Đã bấm nút** trong chat. Bot kiểm tra ESP32 và báo đã thu được, chưa nhận được hoặc tín hiệu chưa khớp. Hướng dẫn giữ nguyên cho đến khi bạn kiểm tra; nút này chỉ đọc kết quả, không tự coi thao tác bấm là đã học thành công. Mẫu RAW chưa giải mã vẫn cần xác nhận riêng.
5. Nếu chọn **Không**, có nút **Hướng dẫn dò mã** và **Cách hướng LED phát**. Chuẩn bị máy đang tắt, bấm **Máy đang tắt**, **Phát thử ON**, rồi chọn **Máy đã bật**, **Máy chưa bật** hoặc **Thử lại mẫu này** theo kết quả thực tế.
6. Khi hồ sơ được lưu, bấm **Bắt đầu điều khiển**, chọn máy nếu cần rồi nhập lệnh điều khiển.

Không biết model nhưng biết hãng vẫn có thể thử từng bộ mã của hãng khi mất remote. Nếu chưa có hãng trong danh mục hoặc thử hết các mẫu vẫn không được, cần kiểm tra tem dàn lạnh để tìm đúng dòng, bổ sung bộ mã hoặc học từ remote mượn/thay thế đang điều khiển được máy. Hệ thống chưa thể tạo mã mới chỉ từ tên máy. Model ghi **Cần remote để học** chưa có bộ mã phát để dò trong bản hiện tại. Mẫu RAW chưa giải mã chỉ dùng lại các trạng thái đã thu.

Mục **Hồ sơ điều hòa** ở cột phải dùng cùng các bước với khung chat. Bấm **Hướng dẫn sử dụng** bất kỳ lúc nào để đọc lại. Sau khi cập nhật mã Python, dừng tiến trình bằng Ctrl+C, chạy lại `python app.py --port 8000` rồi tải lại web bằng Ctrl+F5.

---

## Tài liệu bản hybrid trước đây

Chatbot đã được chỉnh để dùng đúng firmware của bạn:
`D:\datn\SmartIR_ESP32S3_Firmware-main\iot_ir_ac_hybrid`.

[Giao diện hybrid (mô phỏng)](docs/chat-hybrid-preview.jpg) · [Kết quả kiểm tra](docs/KIEM_TRA.md)

**Không nạp bản độc lập `firmware/AC_Chat_S3` của lần thử trước.** Dùng profile,
mã remote, GPIO và bảng phân vùng của bản hybrid đã chạy được.

Đã bổ sung [bản sửa trạng thái pair và quyền nhận IR](docs/SUA_LOI_PAIR.md).
Lệnh Serial mới: `cancel` để thoát phiên pair/learn đang chờ mà không xóa profile.

## Những thay đổi

- Thêm `ac_chat_api.cpp/.h`, `ac_chat_config.example.h`, file key riêng `ac_chat_config.h`.
- Thêm khởi tạo/poll HTTP trong `iot_ir_ac_hybrid.ino`, cùng tùy chọn Wi-Fi local.
- HTTP gọi đúng `acHybridDriver.sendPower(...)` và `applyClimate(...)` như Serial cũ.
- Bản HTTP ban đầu giữ nguyên 26 file gốc ngoài sketch. Bản sửa pairing sau đó
  cập nhật thêm ac_onboarding.h và tách enum/kiểm tra trạng thái sang ac_onboard_phase.h.
  Hàm phát IR, GPIO, profile/raw store, định dạng NVS và bảng phân vùng giữ nguyên.
- Chatbot trên máy tính nhận firmware ID `iot-ir-ac-hybrid-chat-1`; dùng profile
  trên bo và không gửi lệnh pair/học lại qua HTTP.

Bản sao trước khi sửa nằm ở:
`D:\hoan datn\AC_Chat_Local\backups\hybrid_before_http_3de102ff`.
Thư mục `build_artifacts` giữ binary/config của bản build cũ trên máy tính;
đây không phải bản sao flash/NVS đã đọc từ bo.

## Chạy trên máy tính

Mở **http://127.0.0.1:8000**. Máy chủ chạy nền, mặc định **MÔ PHỎNG**.
Chạy lại bằng `CHAY_CHATBOT.cmd` hoặc `python app.py` trong thư mục này.
Python 3.10+, không cần pip/API AI. Đây là chatbot hiểu lệnh theo quy tắc,
chưa phải hội thoại AI tự do.

Lệnh: `bật điều hòa`, `tắt điều hòa`, `đặt 26 độ`, `tăng 1 độ`, `giảm 2 độ`,
`trạng thái`, `trợ giúp`. Nhận cả không dấu. Một câu một lệnh, nhiệt độ nguyên
16–30°C, mỗi lần tăng/giảm 1–5°C. Bật dùng power ON của profile cũ, không tự ép 26°C.

## Nạp bản hybrid có HTTP

1. Mở đúng `iot_ir_ac_hybrid.ino` trong đường dẫn firmware gốc ở trên.
2. Dùng lại board, flash, PSRAM và **Partition Scheme của bản đã chạy**.
   **Giữ Erase All Flash Disabled** để không xóa NVS/profile/mã remote.
   Không dùng partitions.csv của bản độc lập cũ.
3. Giữ `WIFI_SSID`/`WIFI_PASS` thật trong config.h. Nếu còn giá trị mẫu thì điền
   thông số của bản bạn đã nạp; không chia sẻ mật khẩu.
4. Giữ các thư viện của bản hybrid: dtg, IRremoteESP8266. Lớp HTTP dùng thêm
   ArduinoJson 7.4.3, WebServer/WiFi của ESP32 core; máy tính này đã có chúng.
5. `ac_chat_config.h` đã chứa key riêng, cùng key đã lưu cho chatbot ở
   `data/config.json`. Không cần chép key bằng tay, không đưa hai file này lên repo/báo cáo.
6. Build/Upload, Serial Monitor **115200 baud**. Đọc dòng:
   `[CHAT] API: http://<IP-thực-tế>:8080`.
7. Trong chatbot mở **Kết nối thiết bị**, chọn **ESP32-S3 thật**, nhập địa chỉ có
   `:8080`. Để trống key để giữ khóa đã lưu. Bấm **Lưu và kiểm tra kết nối**.
8. Nếu bo đã có profile hoạt động, dùng ngay. **Không cần pair/học lại** chỉ vì
   thêm chatbot. Khi cần mã RAW mới, vẫn dùng Serial `learn cool_26`; pairing
   vẫn dùng `pair` theo quy trình cũ.

Chưa tự nạp bo trong phiên này. Giữ nguyên sơ đồ GPIO4/5/6/7/8 của bạn.
ESP32 dùng Wi-Fi 2.4 GHz; máy tính dùng Wi-Fi/Ethernet cùng LAN.

## Chế độ local / DTG

File `ac_chat_config.h` riêng hiện đặt `AC_CHAT_LOCAL_ONLY=1`: dùng Wi-Fi từ
config.h, bỏ qua dtg.begin/run để không chờ cloud. IR/pairing vẫn như cũ;
điều khiển local không cần Internet. Đổi thành 0 nếu muốn giữ DTG Wi-Fi/MQTT
và thêm HTTP; khi đó DTG có thể làm HTTP chậm lúc mất kết nối cloud.
File example mặc định 0 để giữ hành vi DTG khi chưa có cấu hình riêng.

## Xác nhận lệnh và giới hạn

“Đã phát IR” nghĩa là driver trả thành công, chưa chứng minh điều hòa phản hồi.
Nhiệt độ trên web là trạng thái yêu cầu, không phải số đo nhiệt độ phòng.
Profile/trạng thái lưu từ lần trước có thể khác máy thực tế sau mất điện.

Với RAW, thiếu cool_XX sẽ bị API từ chối trước khi phát. Không báo mã ON dự phòng
là đã đặt đúng nhiệt độ. Sau power ON, API tạm bỏ mốc nhiệt độ vì mã ON có thể
mang nhiệt độ khác; đặt nhiệt độ tuyệt đối trước khi tăng/giảm.
Đang học/pair qua Serial sẽ chặn lệnh chat. Không tự gửi lại lệnh khi timeout.

Luồng: trình duyệt → Python localhost:8000 → HTTP Wi-Fi :8080 → ac_chat_api →
AcHybridDriver cũ → IR. API: GET /api/status và POST /api/command, header X-AC-Key.
Action: power boolean, temperature 16–30, adjust_temperature −5…−1/1…5.
POST cần request_id và boot_id lấy từ status. Kết quả sent/partial có ir_sent;
partial có thể đã phát nhưng chưa xác nhận đúng nhiệt độ, không tự retry.

Bo giữ 8 kết quả gần nhất chống trùng trong cùng boot; máy tính giữ 128 tin nhắn.
Nhật ký 200 lệnh trong RAM, xuất JSON trước khi dừng. Dùng trên LAN tin cậy,
không mở cổng điều khiển ra Internet. Dừng tiến trình nền đúng ứng dụng bằng:
`& 'D:\hoan datn\AC_Chat_Local\DUNG_CHATBOT.ps1'` trong PowerShell.

Kiểm tra: `python -X utf8 -m unittest discover -s tests -v`, `node --check web/app.js`.
[Kết quả hiện tại](docs/KIEM_TRA.md). Kết quả/ảnh của bản độc lập trước nằm trong
docs/*STANDALONE_V1*, không phải xác nhận bản hybrid đã chạy trên bo.
