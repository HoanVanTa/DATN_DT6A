# Học mẫu remote cho nhiều loại điều hòa

## Nguyên tắc

Dùng một quy trình học chung trên ESP32-S3: thu xung ở GPIO4, giải mã nếu có bộ mã phù hợp, kiểm tra từng bước, lưu hồ sơ riêng và phát ở GPIO5. Mỗi hãng có thể có nhiều giao thức; nhiều hãng cũng có thể dùng chung một giao thức OEM. Tên hãng không đủ để xác định mã IR.

Hai máy đã được người dùng thử điều khiển thực tế là Funiki dùng COOLIX và Daikin tại nhà Hoan dùng DAIKIN152. Chúng là các trường hợp kiểm chứng cho quy trình chung; không chứng minh mọi máy Funiki, Daikin hoặc hãng khác đều tương thích.

Danh mục hiện có 62 cấu hình giao thức/model. Trong đó 60 có bộ tạo lệnh qua IRac; hai mục DAIKIN312 và KELON168 cần nhánh học/phát mẫu phù hợp. Danh mục là tập cấu hình phần mềm để nhận dạng/thử, không phải 62 máy đã thử ngoài thực tế.

## Tần số sóng mang và dữ liệu lệnh

Cần phân biệt hai thành phần:

| Thành phần | Ý nghĩa | Hệ thống hiện tại lấy từ đâu? |
|---|---|---|
| Sóng mang, đơn vị Hz/kHz | Các dao động nhanh bên trong một khoảng phát IR | Cấu hình bộ mã; hoặc giá trị phát RAW do người dùng khai báo và thử |
| Bao xung, đơn vị micro giây | Độ dài các khoảng phát/nghỉ mang dữ liệu | Đo từ đầu ra mắt thu GPIO4 |

KY-022 đưa ra bao xung sau giải điều chế. ESP32 không đo được tần số sóng mang thật của remote bằng đường thu này. Trường `carrier_measured` vì vậy là `false`. Ví dụ 38.000 Hz là cấu hình phát, không có nghĩa remote vừa được đo đúng 38.000 Hz. Các máy có cùng sóng mang vẫn có thể dùng mã lệnh hoàn toàn khác nhau.

Không ép mọi hãng về 38 kHz. Khi đã nhận dạng và có bộ tạo lệnh, dùng mặc định của giao thức; ví dụ bộ mã Panasonic trong thư viện dùng 36.700 Hz. Khi chỉ có RAW, cần khai báo cấu hình phát từ thông tin phù hợp rồi thử trên máy thật. Không tự quét/phát nhiều cấu hình liên tục.

Nguồn: [FAQ của IRremoteESP8266 về RAW và tần số](https://github.com/crankyoldgit/IRremoteESP8266/wiki/Frequently-Asked-Questions), [tài liệu đầu thu giải điều chế của Vishay](https://www.vishay.com/docs/82831/tsop982.pdf).

## Thao tác trên web

1. Mở web AC Chat đang chạy, vào **Tạo hồ sơ**. Dùng ô trống và đặt tên riêng cho chiếc điều hòa; giữ hồ sơ Funiki/Daikin đang dùng ở ô cũ.
2. Chọn hãng trên tem máy. Nếu không biết hãng, chọn **Chưa biết hãng**. Model là tùy chọn; chỉ chọn khi biết đúng mã, không chọn một model gần giống để cố vượt bước.
3. Chọn còn remote. Remote dùng để học phải đang điều khiển được chính chiếc điều hòa đó.
4. Chuẩn bị COOL, mức nhiệt theo hướng dẫn trên web (mặc định 26°C), quạt AUTO nếu có, rồi tắt bằng OFF/POWER. Khi remote bật COOL ở một mức quạt cố định, chương trình đọc mức quạt thật và dùng mức đó cho các bước nhiệt độ.
5. Bấm **Remote đã sẵn sàng**. Hướng remote vào mắt thu GPIO4, bấm ngắn một lần cho mỗi yêu cầu. Không hướng vào LED phát GPIO5 để học.
6. Làm theo chuỗi **BẬT 26°C → 27°C → 28°C → 27°C → 26°C → TẮT**. Nếu chọn nhiệt độ bắt đầu khác, toàn bộ chuỗi dịch theo mức đó. Có thể học thêm quạt trước bước TẮT.
7. Chọn **Đã bấm nút** để xem kết quả thu. Nút này kiểm tra dữ liệu ESP32 đã nhận, không tự tạo mẫu và không ép chấp nhận mẫu sai.
8. Nếu hết thời gian, chọn **Tiếp tục học** để tiếp tục đúng bước. Nếu remote đã ở mức đang chờ, dùng **Remote đã ở mức cần thu?** để xem cách chuẩn bị lại.
9. Khi hoàn tất, hồ sơ được lưu vào flash. Hướng LED phát vào mắt nhận điều hòa; thử riêng BẬT, TẮT, ít nhất hai mức nhiệt và các mức quạt cần dùng. Ghi rõ chức năng nào đã được máy thật chấp nhận.

Trong lúc học IR, firmware tạm dừng việc lấy khung VL53L8CX. Kết thúc hoặc hủy phiên học sẽ cho cảm biến tiếp tục chạy.

## Hệ thống chọn cách điều khiển như thế nào?

| Kết quả thu | Cách sử dụng |
|---|---|
| Nhận dạng được trạng thái và có bộ tạo lệnh | Dùng giao thức/model để tạo lệnh trong giới hạn hồ sơ. Không cần thu từng nhiệt độ. |
| COOLIX đã đối chiếu được mẫu | Giữ cách phát đã dùng cho Funiki: mẫu thời gian thu thực tế kết hợp dữ liệu do bộ mã COOLIX tạo. |
| DAIKIN152 có mẫu đầy đủ và checksum đúng | Giữ các byte đặc thù cùng thời gian xung từ remote; cập nhật trường cần thay đổi và checksum. |
| Chưa giải mã được, nhưng mẫu qua kiểm tra xung | Yêu cầu người dùng đối chiếu trạng thái rồi xác nhận RAW. Chỉ phát lại tổ hợp đã thu. |
| Giải mã được nhưng chưa có bộ tạo lệnh chung | Lưu trạng thái cùng xung để phát RAW; không tuyên bố có thể sinh mọi nhiệt độ/quạt. |
| Mẫu nhiễu, tràn, khung Daikin thiếu hoặc checksum sai | Thu lại, không dùng xác nhận RAW để biến khung hỏng thành mẫu hợp lệ. |

Ví dụ RAW mới học COOL/quạt THẤP ở 26–28°C thì không thể tự tạo 23°C/quạt CAO. Bảng điều khiển phải tuân theo các tổ hợp đã lưu. Với giao thức có bật/tắt kiểu đổi trạng thái, cần đồng bộ máy đang bật hay tắt khi ứng dụng yêu cầu.

## Khi thêm một dòng máy mới

Ghi lại hãng/model dàn lạnh, mã remote, hồ sơ/giao thức nhận dạng, các mẫu xung đã thu và kết quả thử từng lệnh trên máy. Nếu bộ tạo lệnh chuẩn chưa phù hợp, dùng dữ liệu này để bổ sung adapter riêng; không suy ra mã mới chỉ từ tên hãng hay tần số sóng mang.

Kiểm thử trên PC kiểm tra cấu trúc và quá trình giải mã. Việc máy thật nhận lệnh vẫn cần quan sát thực tế. Các mẫu chưa được thử ngoài thực tế giữ trạng thái chưa xác nhận.
