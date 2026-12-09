# Kiến trúc hồ sơ điều hòa

## Luồng sản phẩm

```mermaid
flowchart TD
  A[Cấp nguồn] --> B[Đọc bộ nhớ và hồ sơ đang chọn]
  B --> C[Chọn hãng, model và vị trí máy]
  C --> D{Còn remote gốc?}
  D -->|Có| E[Hướng dẫn COOL, AUTO, 25°C rồi OFF]
  E --> F[Thu ON, tăng hai lần, giảm hai lần]
  F --> G[Học quạt tùy chọn, thu OFF]
  G --> H[Lưu hồ sơ có xung và nhãn trạng thái]
  D -->|Mất| I[Lọc ứng viên giao thức và model]
  I --> J[Người dùng xác nhận máy đang tắt]
  J --> K[Gửi một lệnh ON theo yêu cầu]
  K --> L{Người dùng báo đã bật?}
  L -->|Chưa| M[Chuẩn bị ứng viên tiếp theo, chờ yêu cầu thử]
  M --> K
  L -->|Đã bật| N[Lưu cấu hình đã khớp, dừng tìm]
  H --> O[Thử từng chức năng và ghi xác nhận]
  N --> O
  O --> P[Điều khiển hồ sơ đang chọn]
```

Wi-Fi, chatbot và OLED sẽ bao quanh luồng này ở giai đoạn tiếp theo. Bản hiện tại dùng Serial để chạy cùng logic ứng dụng; chưa có cổng HTTP hoặc màn hình.

## Phân chia trách nhiệm

| Thành phần | Trách nhiệm |
|---|---|
| Chatbot sau này | Hiểu lời người dùng, chọn hành động có cấu trúc, hỏi lại khi thiếu máy/mức nhiệt độ |
| SmartIrApp | Chọn hồ sơ, điều phối học/tìm, lưu, trả sự kiện UI và kết quả lệnh |
| LearningWizard | Kiểm tra thứ tự, trạng thái, giao thức/model, nhiễu, timeout; không phát IR |
| DiscoverySession | Quản lý tập ứng viên và phản hồi người dùng; không tự phát hoặc tự suy đoán máy đã nhận |
| CommandPlanner | Giới hạn nhiệt độ, giữ quạt khi đổi nhiệt độ, giữ nhiệt độ khi đổi quạt, kiểm tra trạng thái nguồn trước đó |
| IrAdapter | Thu xung, giải mã, chuyển trạng thái chung, phát mẫu RAW hoặc encoder giao thức |
| ProfileStore + FfatStorage | CRC, hai bản ghi và lưu vào FFat |
| UiSink sau này | Chuyển sự kiện cùng luồng sang OLED/app, không tạo logic học khác |

Không cho mô hình AI tự tạo mảng xung hay quyết định đã điều khiển thành công. Firmware kiểm tra mọi lệnh trước khi phát. Lệnh Serial và HTTP sau này phải gọi cùng `execute()`.

## Hồ sơ

Mỗi hồ sơ lưu tên máy/model/vị trí, hãng/mẫu người dùng chọn, giao thức, model decoder/encoder, giới hạn nhiệt độ, khả năng quạt, cấu hình sóng mang và nguồn bằng chứng. Tối đa 10 mẫu, mỗi mẫu tối đa 1024 khoảng thời gian uint32 tính bằng microsecond. Mẫu quá dài hoặc tràn không bị cắt ngắn rồi coi là hợp lệ.

Xung thu được, trạng thái giải mã và nhãn người dùng là ba loại dữ liệu riêng:

- `semantic=true`: thư viện giải mã được lệnh điều khiển thành trạng thái.
- `user_labelled=true`: người dùng xác nhận màn hình remote cho mẫu chưa giải mã; chưa chứng minh tín hiệu hợp lệ trên máy.
- Native/model-derived: dùng encoder để sinh trạng thái chưa thu; không ghi giả một mẫu học mới.

Mã giao thức không xác định duy nhất hãng. Ví dụ COOLIX có nhiều hãng/OEM; không tự gán mọi mã COOLIX là Funiki. `deviceHint` giữ hãng/mẫu do người dùng chọn; `catalogId` chỉ template giao thức.

Backend:

| Backend | Cách phát |
|---|---|
| `native_protocol` | IRac sinh trạng thái qua encoder tương ứng |
| `coolix_measured` | Đối chiếu gói COOLIX rồi dùng bao xung đã đo làm mẫu; phần dữ liệu mới vẫn do encoder sinh |
| `raw_only` | Chỉ phát nguyên tổ hợp đã thu và gán nhãn; không ghép các nút thành mã mới |

COOLIX giữ mẫu ON/OFF nguyên gốc khi phù hợp trạng thái yêu cầu. Nếu mẫu ON đã học chứa 25°C mà mục tiêu đã đổi thành 26°C, firmware sinh gói 26°C thay vì âm thầm trở về 25°C. Riêng mẫu Funiki nhập từ bản cũ dùng ON nguyên gốc AUTO 25°C và đánh dấu chưa biết mục tiêu để người dùng đặt lại bằng lệnh tuyệt đối.

## Mức bằng chứng

| Giá trị xuất | Ý nghĩa |
|---|---|
| `candidate` | Mẫu thư viện hoặc bản nháp chưa hoàn tất |
| `learned_from_remote` | Hoàn tất chuỗi học, có xung và nhãn; chưa chứng minh máy nhận |
| `matched_without_remote` | Người dùng xác nhận một lần ON từ ứng viên; không có dữ liệu học remote |
| `verified_basic` | Người dùng đã xác nhận ON, OFF, ít nhất hai nhiệt độ; chưa xác nhận mọi mức/quạt |

`evidence_source`: 0 = học remote, 1 = thử không remote, 2 = nhập dữ liệu Funiki trước đây. `verification_origin`: 0 = chưa có, 1 = có xác nhận trong ứng dụng này, 2 = xác nhận nhập từ phiên trước. Sau xác nhận mới, các mask tích lũy vẫn có thể gồm lịch sử nhập cũ; trường nguồn này không phải nhật ký nguồn riêng cho từng bit. Thông tin không thay thế thử nghiệm thực tế.

Mask nhiệt độ: bit `N-17` tương ứng N°C. Mask quạt: AUTO=1, LOW=2, MEDIUM=4, HIGH=8. `verified_power`: ON=1, OFF=2. Có mask học, mask kiểm chứng và `fan_mask` khả năng encoder riêng.

`target` là trạng thái lệnh/remote đã quan sát, không phải dữ liệu đọc ngược từ dàn lạnh. `physical_acknowledged=false` vì chưa có cảm biến/đường phản hồi từ điều hòa. Các giao thức bật/tắt kiểu đổi trạng thái cần `sync on/off` khi chưa biết nguồn trước đó; không suy ra trạng thái máy từ một mã toggle.

## Sóng mang và tìm khi mất remote

Không đo sóng mang bằng KY-022. Cấu hình mặc định thuộc từng giao thức; ví dụ nguồn Panasonic dùng 36700 Hz, không ép tất cả về 38 kHz. Lượt tìm không remote duyệt mặc định của tất cả ứng viên trước, sau đó 38/36/40/33 kHz, duty 33% khi ghi đè. Tìm trong phạm vi hữu hạn và cần người dùng xác nhận từng lượt.

`calibrate()` của thư viện bù chi phí thời gian của bộ phát phần mềm; có một xung hiệu chỉnh khi gửi lần đầu ở cấu hình tương ứng. Nó không đo quang học tần số remote hoặc LED. Sai số xung thực tế vẫn cần oscilloscope/logic analyzer và phần cứng thích hợp nếu cần chứng minh chính xác.

Ghi đè tần số/duty/thời gian là trạng thái dùng chung trong bản thư viện riêng, chỉ tồn tại trong phiên gửi và được xóa sau đó. Hiện mọi thao tác chạy tuần tự trên vòng lặp ứng dụng. Khi tích hợp HTTP, phải xếp lệnh vào vòng lặp này; không chạy song song nhiều tác vụ IR.

## Lưu và nguồn điện

Mỗi ô có hai tệp bản ghi. Ghi vào bản không được chọn, kiểm CRC sau ghi, chỉ sử dụng thế hệ hợp lệ mới nhất. Bản ghi dở/hỏng có thể quay về bản hợp lệ trước. Hai bản ghi giảm rủi ro dữ liệu dở; chưa chứng minh toàn bộ FAT luôn sống qua mọi dạng mất điện. Chưa thử cắt nguồn vật lý trong lúc ghi.

Khởi động không format và không phát IR. Lệnh format FFat cần chuỗi `storage init CONFIRM`, chỉ có tác dụng format khi chưa mở được filesystem. Selected slot nằm trong namespace NVS riêng `smartir3_idx`, không sửa cấu hình của sketch cũ.
