# Kết quả quan sát — 2026-10-28

ESP32-S3 nối COM9, VL53L8CX SDA8/SCL9. Máy tính chạy module edge tại
`http://127.0.0.1:8766`. Phạm vi thử: ứng viên trong vùng nhìn, chưa phải tổng người cả phòng.

## Phần mềm và nạp board

- Firmware chỉ cảm biến đã biên dịch bằng esp32 core 3.3.12: 418278 byte chương trình,
  27928 byte biến toàn cục. USB CDC bật, 8×8 / 5 Hz / I²C 100 kHz.
- Đã đọc lại bảng phân vùng hiện hành: NVS ở 0x9000, app0 ở 0x10000.
- Sao lưu thành công 32768 byte từ 0x8000, gồm bảng phân vùng/NVS/otadata, vào
  `backups/partition_nvs_before.bin`. Các lần đọc vùng lớn hơn thất bại với lỗi
  Packet content transfer stopped; **không có bản sao lưu toàn bộ flash thành công**.
- Chỉ ghi vùng ứng dụng mới từ 0x10000 đến 0x76fff, esptool kiểm tra hash thành công.
  Không ghi NVS hoặc firmware IR. Mã bench trước đó còn trong `../VL53L8CX_S3_Presence`.
- Trước khi nạp, bench cũ đang báo lỗi I²C ở thanh ghi 0x7fff. Sau khi nạp bản có
  bước nhả bus và khởi tạo lại, đã quan sát khung đo mới. Chưa chứng minh đã loại
  bỏ hoàn toàn lỗi điện/dây nối khi hoạt động lâu dài.
- Đã qua 9 phép thử: 0/1/2 cụm nhân tạo; nhập cụm; mất nền ở một số ô; cụm đứt;
  khung thiếu/sai/lặp; board khởi động lại; nền dao động; HTTP và session local.
  Các phép thử này không phải đánh giá độ chính xác trên người thật.

## Thử thực tế lần đầu

Người dùng xác nhận cảnh đã thoáng/trống hơn và cảm biến cố định.

- `data/empty_scene_first.jsonl`: 20 khung, 20 lần báo 0, chất lượng good.
- Nền lần đầu chỉ có 38/64 ô ổn định.
- Người dùng xác nhận một người đứng vào: `data/one_person_first.jsonl` có 23 lần
  báo 0 và 2 lần chưa rõ trong 25 khung — **chưa đạt**.
- Có đoạn quan sát sau đó giữ 1 trong 20 khung; lần ghi tiếp
  `data/one_person_stable.jsonl` có 18 lần 1, 5 lần 0, 2 lần chưa rõ — **chưa ổn định**.
- Người dùng xác nhận bước ra: `data/empty_return_first.jsonl` có 20/20 khung báo 0.

## Bản gom cụm đã chỉnh

Thay đổi: nối qua ô chưa có nền ổn định nếu độ sâu hiện tại phù hợp với cụm;
cần ít nhất 3 ô gần hơn nền và ít nhất 6 ô/cụm. Giữ ô nền đã biết ra ngoài cụm.
Khi có thay đổi nhưng cụm chưa đủ, hoặc quỹ đạo vừa mất tạm, trả chưa rõ thay vì 0.
Nâng điều kiện chấp nhận nền lên tối thiểu 40 ô.

Sau khi người dùng xác nhận đã đi ra, lấy lại nền được **43/64 ô ổn định**:

- `data/empty_scene_v2.jsonl`: 25 khung, 24 lần 0 và 1 khung chưa rõ ngay sau
  hoàn tất lấy nền. Cuối đoạn: good, 58/64 ô đo hợp lệ, foreground 0.
- Người dùng xác nhận đứng lại 10 giây: `data/one_person_v2.jsonl` có **43 lần 1,
  2 lần chưa rõ, không có lần 0** trong 45 khung (~9 giây), tốc độ 5–5.1 Hz.
  Hai lần chưa rõ ở khung chỉ số 42 và 44 (đếm từ 0), foreground tương ứng 3 và 0.
  Chưa xác định chính xác thời điểm người dùng rời vùng nhìn.

Kết quả trên là phép thử ngắn ở một cảnh, không phải tỷ lệ chính xác tổng quát.

## Thử hai người — chưa đạt

Người dùng xác nhận hai người đã đứng vào, cùng khoảng 1–1.5 m theo hướng dẫn:

- `data/two_people_v2.jsonl`: 45 khung, **43 lần báo 1, 2 lần chưa rõ, không có lần 2**.
  Cuối đoạn chỉ có một cụm 55 ô, hộp bao trùm cả 8 hàng/8 cột.
- Sau khi người dùng xác nhận đứng tách hơn, `data/two_people_separated_v2.jsonl`:
  45 khung, **17 lần báo 0, 11 lần 1, 17 lần chưa rõ, không có lần 2**.
  Chất lượng: 35 good, 5 low_quality, 5 fragmented. Cuối đoạn một cụm rõ ở phần
  trái ma trận; dữ liệu không tạo được hai cụm/quỹ đạo ổn định.

**Kết luận tại cảnh thử này: chưa có bộ đếm hai người đáng tin cậy.** Không đổi
một cụm lớn thành hai bằng cách ép số lượng theo thông tin người dùng. Không
đánh đồng số cụm ứng viên với số người thật. Phép thử hai người cũng cho thấy
nhãn quality=good chỉ nói đủ dữ liệu để chạy, không chứng minh số đếm đúng.

Theo datasheet ST, góc nhìn ngang/dọc danh định 45°, chéo 65°. Tại mặt phẳng
cách cảm biến 1 m, bề rộng hình học xấp xỉ 0.83 m, cách 1.5 m xấp xỉ 1.24 m
(`2*d*tan(22.5°)`). Đây là tính toán hình học lý tưởng, không phải bảo đảm vùng
phát hiện người. Hai người đứng gần có thể nhập cụm; đứng giãn có thể vượt
ngoài vùng nhìn. Cần chọn vị trí lắp và khoảng cách trước khi chỉnh thêm.

Nguồn: <https://www.st.com/resource/en/datasheet/vl53l8cx.pdf> (bảng FoV).

Hướng tiếp theo cho mục tiêu số người cả phòng: đo kích thước cửa/độ cao lắp,
kiểm tra phủ vùng đi qua ở độ cao người, rồi thử từng người đi vào/ra và khởi
tạo số người ban đầu đã biết. Chưa bật bộ đếm cửa trên giao diện. Không giả định
một cảm biến ở bất kỳ độ cao nào đều phủ hết bề rộng cửa hoặc đếm được hai người cạnh nhau.

## Bắt đầu thử vị trí bên hông cửa

Người dùng xác nhận đã gắn bên hông cửa (kích thước cung cấp: cao 1.9 m,
rộng 0.8 m), lối đi trống. Đã mở lại COM9 qua máy chủ local.

Lần kết nối đầu sau đổi vị trí chưa có khung đo mới: firmware báo ready=false,
trạng thái loading_sensor_firmware/sensor_not_ready và log lặp
`I2C_SHORT_READ reg=0x0006 received=0/1`. Máy chủ từ chối lấy nền do không có
khung mới, không dùng lại nền vị trí cũ. Chưa thử hướng chuyển động hoặc lượt
qua cửa tại mốc này. Snapshot chẩn đoán: `data/door_side_init_failure.json`.

Đã hướng dẫn ngắt USB 5 giây, kiểm tra các dây đang dùng rồi cấp nguồn lại.
Chưa kết luận nguyên nhân lỗi là dây, nguồn, module hay trình tự khởi tạo.

Sau khi người dùng xác nhận đã cấp nguồn lại, phát hiện Arduino Serial Monitor
giữ COM9; đã nhả cổng để máy chủ đọc. Phiên đo mới `09abce273597c4ed` gửi được
khung mới, quan sát 60/64 ô hợp lệ, khoảng 5 Hz. Đã lấy nền khi người dùng xác
nhận lối đi trống, được **53/64 ô nền ổn định**.

`data/door_side_empty_after_powercycle.jsonl`: 25 khung gồm 1 khung kết thúc
lấy nền chưa có kết quả và **24 khung tiếp theo báo 0**, quality good. Đây chỉ
là kiểm tra cảnh trống tại vị trí mới, chưa xác minh hướng hoặc lượt người qua cửa.

## Kiểm tra hướng ở vị trí bên hông — chưa xác nhận được lượt vào

Người dùng xác nhận đã quét tay theo hướng ngoài → trong. File
`data/door_side_orientation_sweep.jsonl` chứa 226 khung trong khoảng 45 giây.
Chỉ 7 khung có ít nhất 3 ô gần hơn nền, trong đó 2 khung có ít nhất 6 ô.
Một đoạn ngắn dịch từ cột trung bình 0 đến khoảng 2.75; phần lớn khoảng cách
foreground của đoạn này ở 1.5–2.6 m. Chưa đủ để gán chắc chiều qua hai nửa bản đồ.

Đã tạo `capture_live.py` để ghi liên tục tới khi kết thúc thao tác, tránh bỏ lỡ
thao tác do cửa sổ ghi cố định quá ngắn. Công cụ đọc API localhost, không mở COM.
Mỗi khung được ghi và flush ngay, có captured_at; có thể kết thúc bằng tạo file
`.stop` có đường dẫn in lúc bắt đầu, thời hạn mặc định 180 giây.

Người dùng được yêu cầu đi một lượt chậm từ ngoài vào trong rồi rời vùng nhìn,
sau đó xác nhận “Đã vào, đang ở trong phòng”. File
`data/door_side_enter_probe_20261028_171835.jsonl` chứa 444 khung trước khi dừng.
File có cả thời gian chuẩn bị/di chuyển trước lúc người dùng báo xong; không
gán mọi đoạn chuyển động thành những lượt qua cửa độc lập.

Phân tích thêm các ô foreground có khoảng cách 100–1000 mm để tách chuyển động
gần cửa khỏi các thay đổi xa 2–2.6 m trong phòng:

- Đoạn khung 221–245 (chỉ số trong file sau khi bỏ metadata): 25 khung có >=6
  ô foreground; khoảng cách median foreground 347–754 mm. Nửa cột 0–3 có
  tối đa 25 ô gần, nửa cột 4–7 chỉ tối đa 3 ô gần.
- Đoạn 329–343: khoảng cách median foreground 400–599 mm, tín hiệu gần tăng
  ở nửa cột 0–3 rồi có thêm nửa 4–7, cuối đoạn còn nửa 0–3. Chưa thấy thứ tự
  phủ hai vùng rõ ràng theo kiểu một lượt đi hết từ A sang B.
- Chỉ dùng phân tích này để đánh giá vùng nhìn. Bộ lọc khoảng cách cửa chưa
  được bật vào bộ đếm trên giao diện; giao diện vẫn là số cụm ứng viên.

**Chưa xác nhận được một lượt vào đúng, chưa gán chiều vào/ra và chưa bật số
người trong phòng.** Cần xem ảnh vị trí/hướng mặt cảm biến so với khung cửa
để kiểm tra đường đi có phủ đủ vùng nhìn hay đang chỉ đi qua một mép.

## Làm rõ bối cảnh và bổ sung A/B

Người dùng làm rõ chưa gắn cảm biến ở cửa thật, chỉ mô phỏng lối đi rộng
tương ứng 0.8 m. Các mục thử vị trí bên hông bên trên được hiểu là ở bố trí
mô phỏng; chưa có kiểm định tại cửa thật.

Đã thêm chẩn đoán A/B vào giao diện: chia bản đồ theo hàng/cột, xét thay đổi
gần hơn nền >=150 mm trong 100–1000 mm, đánh dấu ô thỏa điều kiện. Không phát
sự kiện vào/ra hoặc thay đổi bộ đếm phòng. Không thay firmware hay khởi động
lại máy chủ; tiếp tục dùng khung hiện tại và nền 53 ô.

Qua 7 phép thử Node cho A/B: thứ tự kích hoạt hai vùng; bỏ đối tượng xa;
thiếu phép đo; khung lặp hoặc ngừng cập nhật; thiếu nền; đổi trục; dữ liệu
stale/chưa lấy nền. Kiểm tra trình duyệt với dữ liệu thật: COM9 đang đọc,
A và B đều hiển thị 0 ô thay đổi lúc quan sát. Chưa thử người đi với màn hình
A/B mới tại thời điểm ghi mục này.

Người dùng đã thử và báo thấy thứ tự A → cả hai → B (hoặc ngược lại), đồng thời
xác nhận đang chọn trục Cột. Tuy nhiên phát lại 590 khung trong
`data/simulated_gate_ab_probe_20261028_173732.jsonl` bằng chính lớp GateProbe
cho thấy A tối đa 20 ô, B tối đa 4 ô, chưa bật B ở ngưỡng 5. Có các đoạn thiếu
phép đo cục bộ được báo chưa rõ. Do kết quả ghi và quan sát người dùng chưa
khớp, **chưa xác nhận lượt qua đủ A/B**; chưa tăng số lượt hoặc số người.

Chuẩn bị phép thử giữ tờ giấy/bìa sáng màu chính diện mặt cảm biến ở 30–40 cm
để kiểm tra phủ hai nửa trước khi thử người đi tiếp. Ảnh giao diện đã lưu tại
`data/simulated_gate_ab_ui.png`.

Người dùng xác nhận đang giữ giấy/bìa trước cảm biến. Đã đọc trực tiếp 26 khung
trong khoảng 5 giây, lưu `data/simulated_gate_plate_held.jsonl`. Cuối đoạn:
64/64 ô hợp lệ, tất cả status 5; khoảng cách 58–71 mm, foreground 53 ô. Đây là
khoảng cách cảm biến báo, chưa đối chiếu bằng thước với khoảng cách vật thật.

Phát hiện giới hạn chẩn đoán: A/B loại vùng dưới 100 mm nhưng lúc đó hiển thị
chưa có tín hiệu, dễ hiểu nhầm là không có vật. Đã sửa để một vùng có >=5 ô
thay đổi hợp lệ dưới 100 mm trả **chưa rõ** và cảnh báo vật quá sát. Qua thêm
phép thử này, tổng 8 phép thử A/B đều đạt. Phát lại chính 26 khung tờ giấy dưới
100 mm bằng mã mới trả `??` ở cả 26 khung, thay cho `00` trước sửa.

Đã yêu cầu đặt vật ở khoảng 30 cm, đối chiếu bằng thước nếu có, để kiểm tra
khoảng cách và hai vùng. Chưa kết luận đã đo đúng 30 cm tại mốc này.

## Tờ giấy sau khi người dùng báo đặt khoảng 30 cm

Người dùng xác nhận đã đặt giấy cách khoảng 30 cm. Đã đọc ngay 21 khung trong
khoảng 4 giây, lưu `data/simulated_gate_plate_30cm.jsonl`. Cả 21 khung quality
good; cuối đoạn 64/64 ô hợp lệ, tất cả status 5, tốc độ 5 Hz.

Phát lại bằng GateProbe trục Cột: **19/21 khung cả A và B có tín hiệu**, hai
khung chỉ A. A tối đa 22 ô thay đổi, B tối đa 14 ô. Cuối đoạn A có 9 ô và B có
7 ô, cả hai đều có tín hiệu. Phép thử này xác nhận cả hai nửa bản đồ có thể
nhận vật trong bố trí hiện tại, không phải xác nhận một lượt người qua.

Khoảng cách các ô thuộc mảng giấy nổi bật cuối đoạn chủ yếu 168–221 mm ở
phần trên bản đồ; vài ô gần phía dưới 306–354 mm. Nhiều ô khác vẫn đo nền xa.
Chưa xác minh khoảng cách giấy bằng thước/độ nghiêng nên **không coi đây là
kiểm định đo chính xác 30 cm**. Đã báo người dùng có thể bỏ giấy xuống sau
khi đọc xong. Bước tiếp theo là kiểm tra thứ tự A/B bằng chuyển động qua lại,
chưa bật lượt vào/ra hoặc số người phòng.
