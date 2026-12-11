# Hướng dẫn hồ sơ nhiều máy điều hòa

Serial Monitor: **115200 baud**, chọn **Newline**. Nhập mỗi dòng riêng. Câu lệnh dùng chữ thường; `CONFIRM` viết hoa đúng như ví dụ.

## 1. Chọn máy trước

Xem danh mục:

```text
catalog
catalog brand:daikin
catalog ARC480A5
catalog Mitsubishi_Heavy
```

Ghi hãng, model dàn lạnh và mã remote nếu còn đọc được. Chọn đúng mã trong cột `id` của `CATALOG.md` khi đã biết biến thể. Tên hồ sơ có thể chứa model và vị trí đặt máy:

```text
setup start 0 Funiki Funiki RG10B phong khach
```

- `0`: ô lưu, từ 0 đến 7. Dùng ô khác cho máy khác.
- `Funiki`: hãng để nhận dạng từ remote. Có thể nhập mã model đã có trong danh mục, ví dụ `RG10B(E)/BGEF`, hoặc ID `funiki_rg10b` để chọn đúng template COOLIX của bộ Funiki đã thử trước đây.
- Phần còn lại: tên máy/model/vị trí, tối đa 47 byte UTF-8; tên không dấu chứa được nhiều ký tự hơn.
- Hãng có khoảng trắng dùng `_`, ví dụ `Mitsubishi_Heavy`.
- Dùng `brand:daikin` để chọn cả hãng Daikin, vì `daikin` trùng ID của mẫu DAIKIN chuẩn. Mã model đã khai báo được so khớp cả khi khác viết hoa hoặc dấu gạch nối.

Nhập hãng chưa có trong danh mục vẫn có thể học với remote. Nhánh mất remote cần có ứng viên phù hợp trong danh mục. Tên hãng đơn thuần không chứng minh giao thức; nhiều hãng dùng chung bộ mã OEM.

Sau `setup start`, thiết bị hỏi còn remote hay không. Chọn một trong hai nhánh dưới đây. Chưa phát IR ở bước chọn máy.

## 2A. Còn remote gốc: học theo hướng dẫn

```text
setup remote yes
```

Chuẩn bị remote: bật màn hình, chọn **COOL/bông tuyết**, quạt **AUTO**, đặt **25°C**, rồi bấm OFF trên remote. Chỉ sau khi chuẩn bị xong mới nhập:

```text
learn ready
```

Hướng remote vào KY-022, cách khoảng 0,5–1 m. Bấm từng bước và chờ thiết bị hiện bước tiếp theo:

| Bước | Thao tác trên remote |
|---|---|
| ON | Bấm POWER để màn hình bật; giữ COOL, AUTO, 25°C |
| Tăng 1 | 25 → 26°C |
| Tăng 2 | 26 → 27°C |
| Giảm 1 | 27 → 26°C |
| Giảm 2 | 26 → 25°C |
| Chọn học quạt | Gõ `learn fans` hoặc `learn skip` |
| Quạt, nếu học | Lần lượt THẤP → VỪA → CAO → AUTO, giữ 25°C; chờ hướng dẫn mỗi mức |
| OFF | Bấm POWER để màn hình tắt |

Không giữ nút; cách các lần bấm khoảng 1–2 giây. Khi chọn FAN phải đi qua các nấc trung gian, bấm chậm đến đúng mức đang được yêu cầu. Mẫu sai nhiệt độ/quạt/giao thức không làm tiến sang bước tiếp theo.

Thiết bị chấp nhận mức khởi đầu khác nếu giải mã được và còn chỗ tăng hai độ, nhưng nên chuẩn bị 25°C đúng hướng dẫn. Học xong OFF sẽ tự lưu và chọn hồ sơ mới. Hồ sơ cũ cùng ô chỉ thay khi bản mới học xong và lưu thành công.

Nếu quá 90 giây không có mẫu đúng:

```text
learn retry
```

Lệnh tiếp tục đúng bước đang dừng, không bắt học lại từ đầu. `learn cancel` hủy thiết lập; hồ sơ đã lưu vẫn còn. Nếu báo lỗi lưu sau khi hoàn tất, dùng `learn save` để thử lưu lại trước khi hủy.

Khi học tăng hoặc giảm nhiệt độ, chọn **Chuẩn bị thu lại** trên web hoặc gõ `learn reposition` để tạm dừng ngay. Đưa remote về mức được ghi trong phần chuẩn bị. Ví dụ, để thu lại 26 → 27°C, đưa remote về 26°C lúc đang tạm dừng, chọn **Bắt đầu thu lại** hoặc gõ `learn retry`, rồi hướng remote vào mắt thu và bấm tăng một lần lên 27°C.

### Nếu hiện RAW_CONFIRM_REQUIRED

Mẫu chưa giải mã được trạng thái. Kiểm tra màn hình remote đúng với bước yêu cầu rồi mới gõ `learn accept`; gõ `learn reject` để bỏ mẫu và thu lại. Mẫu có thể là tín hiệu chưa hỗ trợ hoặc nhiễu; xác nhận bằng tay không chứng minh nó điều khiển được máy.

Hồ sơ RAW chỉ phát lại đúng tổ hợp đã thu. Với chuỗi trên, thường chỉ có 25/26/27°C quạt AUTO; không tự có đủ 17–30°C hoặc mọi tổ hợp quạt/nhiệt độ. Cần khai báo cấu hình phát trước khi thử:

```text
profile raw-config 0 38000 33
```

38000 Hz/33% ở đây là giá trị người dùng yêu cầu, không phải tần số đo từ remote. Nếu không nhận, kiểm tra đường thu/phát và model trước khi kết luận do tần số.

## 2B. Mất remote: thử bộ mã theo hãng/model

Ví dụ tạo ô 1 cho Daikin:

```text
setup start 1 ARC480A5 Daikin ARC480A5 phong ngu
setup remote no
```

`ARC480A5` là mã model đã đối chiếu, ánh xạ tới ứng viên `daikin152`. Có thể dùng ID đó trực tiếp. Nếu chưa biết model, nhập `brand:daikin` để thử các biến thể của hãng và ghi model trên tem vào phần tên. Firmware chỉ tự ánh xạ những mã model đã khai báo trong bảng; nếu không tìm thấy, đừng chọn một hãng khác để thử bừa.

1. Cấp điện cho điều hòa, để máy **đang tắt**, hướng LED phát vào mắt nhận.
2. Xác nhận trạng thái rồi yêu cầu thử:

```text
discover ready off
discover try
```

3. Đợi máy phản ứng và trả lời đúng một lựa chọn:

```text
discover yes
```

Máy đã bật: dừng tìm và lưu ứng viên. Hoặc:

```text
discover no
```

Máy chưa bật: chuẩn bị ứng viên kế tiếp, **chưa phát thêm**. Đọc cấu hình mới rồi tự gõ `discover try` khi muốn thử tiếp.

Muốn thử lại cùng cấu hình, dùng `discover retry`, kiểm tra máy đang tắt, rồi nhập lại `discover ready off` và `discover try`. `discover cancel` hủy; `discover status` xem bước hiện tại.

Thứ tự tìm: mọi ứng viên phù hợp ở cấu hình sóng mang riêng của giao thức, sau đó lần lượt 38/36/40/33 kHz, duty 33% cho các lượt ghi đè. Số lượt tối đa bằng số ứng viên của hãng × 5. Hết danh mục thì dừng. Không coi hãng/model lạ là máy đã hỗ trợ; không tự đánh dấu biết tần số gốc.

Hồ sơ tìm được chỉ có bằng chứng người dùng xác nhận **ON**. Cần kiểm tra OFF, hai mức nhiệt độ trở lên và quạt riêng. Các mã chưa thu được sinh bằng encoder giao thức, không gắn nhãn “đã học từ remote”.

## 3. Tự điều khiển và xác nhận từng chức năng

Chọn ô trước:

```text
profiles
profile select 0
status
```

Các lệnh điều khiển:

| Lệnh | Tác dụng |
|---|---|
| `power on` / `power off` | Gửi lệnh bật/tắt |
| `temp 25` | Đặt 25°C ở COOL; có thể bật máy theo giao thức |
| `temp +` / `temp -` | Tăng/giảm 1°C so với trạng thái lệnh đang biết |
| `fan auto` / `fan low` / `fan medium` / `fan high` | Chỉnh quạt, giữ nhiệt độ mục tiêu; có thể bật máy |
| `sync on` / `sync off` | Chỉ ghi nhận trạng thái do người dùng quan sát, không phát IR |

Sau khởi động/chọn hồ sơ, nhiệt độ và trạng thái máy có thể chưa biết. Dùng nhiệt độ tuyệt đối trước `temp +`/`temp -`. Với giao thức có nút nguồn kiểu đổi trạng thái, thiết bị yêu cầu `sync on/off` trước khi phát nếu chưa biết máy đang bật hay tắt. `sync` không xác nhận nhiệt độ.

Khoảng cho phép được in trong hồ sơ: mặc định 17–30°C; một số mẫu từ 18°C. Hồ sơ RAW còn bị giới hạn ở tổ hợp đã thu. Các mức quạt từ encoder vẫn cần thử trên model thật.

Mỗi lần gửi xong, quan sát máy rồi ghi kết quả của đúng chức năng vừa gửi:

```text
power on
```

Nếu máy bật, gõ `verify power yes`; nếu không, `verify power no`. Tương tự sau lệnh nhiệt độ dùng `verify temp yes/no`, sau quạt dùng `verify fan yes/no`. **Không dán cả chuỗi kiểm chứng khi chưa quan sát.** Thiết bị chỉ nhận xác nhận cho lệnh vừa phát; `sent` nghĩa đã gửi IR, không phải điều hòa đã nhận.

Nhãn `verified_basic` cần đã xác nhận ON, OFF và ít nhất hai nhiệt độ khác nhau; không đồng nghĩa mọi nhiệt độ/quạt đã thử. Xác nhận thành công trước đây được lưu như lịch sử khả năng; một lần báo `no` mới không tự xóa lịch sử thành công cũ.

## 4. Dùng lại mẫu Funiki đang có

```text
profile import-funiki 0
```

Đây là nhập dữ liệu cũ vào ô 0, thay hồ sơ ô đó nếu đã tồn tại. Mẫu ON/OFF lấy nguyên từ bản Funiki trước; ON gốc là AUTO 25°C. Sau ON hãy dùng `temp 25` để vào COOL và đặt mục tiêu trước khi tăng/giảm. Phạm vi 17–30°C, quạt thấp/vừa/cao là phần encoder; chỉ các mẫu đã thu/xác nhận trước được ghi đúng nguồn. Bản đa hồ sơ cần thử lại thực tế.

## 5. Xem, lưu log và xóa

```text
profile show 0
profile export 0
```

`show` in thông tin hồ sơ; `export` thêm xung `raw_us`, nhãn bước, mã giải được và nhãn do người dùng xác nhận. Có thể chép dòng JSON `profile_export` vào tệp làm dữ liệu đồ án. Đây là xuất dữ liệu phân tích; bản hiện tại chưa có lệnh nhập JSON trở lại.

```text
profile delete 0 CONFIRM
```

Lệnh xóa riêng hồ sơ ô 0. Không dùng `storage init CONFIRM` như cách sửa mọi lỗi: khi FFat không mở được, khởi tạo có thể xóa dữ liệu toàn phân vùng đó.

## 6. Khi thu/phát chưa đúng

- Nguồn và dây theo mạch hiện tại: KY-022 VCC → 3V3, OUT → GPIO4, GND chung; mạch transistor phát TSAL6200 nhận GPIO5, nguồn phát theo mạch đã dùng thành công. Không đưa tín hiệu OUT 5V thẳng vào GPIO ESP32-S3.
- `overflow`/`bad_envelope`: chờ đúng bước, bỏ giữ nút, thử khoảng cách 0,5–1 m, tránh chiếu LED phát sát đầu thu và kiểm tra dây/nguồn. Chưa nên nhận nhiễu là một mã đã học.
- `wrong_temperature`/`wrong_fan`: xem đúng số và quạt trên remote, giữ COOL.
- `wrong_protocol`/`wrong_model`: kiểm tra mẫu đã chọn. Nếu chỉ biết hãng, học bằng tên hãng để nhận dạng thay vì ép một mẫu khác.
- `previous_power_unknown`: quan sát máy rồi `sync on/off`.
- `raw_combination_not_learned`: tổ hợp này chưa có mẫu RAW; không thể tự suy ra mã.
- `PROFILE_SAVE_FAILED`: không tắt nguồn hoặc hủy vội; thử lệnh lưu lại sau khi kiểm tra bộ nhớ.
- Mắt thu đọc được tín hiệu chưa chứng minh mạch phát đủ công suất hoặc đúng hướng. Không phát lại liên tục để thay cho việc xác nhận từng lần.
