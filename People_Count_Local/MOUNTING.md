# Bước thử cửa rộng 0.8 m, cao 1.9 m

Để dùng sơ đồ cửa và thuật toán trong web ghép hiện tại, xem [Đếm qua cửa và đánh giá](DEM_QUA_CUA_VA_DANH_GIA.md).

**Cập nhật theo xác nhận của người dùng:** hiện chưa gắn ở cửa thật; đang mô
phỏng lối đi có chiều rộng tương ứng. Các phép thử trước và sau ở vị trí này
đều là thử mô phỏng, không phải kiểm định lắp đặt tại cửa thực tế.

Bước đang làm: giữ nguyên cảm biến, chọn tuyến đi ngang mặt đo ở khoảng
40–60 cm và quan sát hai vùng A/B trên giao diện localhost. Căn tuyến đi để
thấy thứ tự A → B hoặc B → A trước khi xây dựng bộ đếm lượt.

Người dùng cung cấp kích thước ngày 2026-10-28: cao 1.9 m, rộng 0.8 m.
Trong phương án thử này tạm coi 1.9 m là giới hạn độ cao lắp. Nếu có vị trí
gắn cao hơn phía trong phòng, cần đánh giá lại phương án nhìn từ trên xuống.

## Vì sao cần đổi cách đặt

Với góc nhìn ngang/dọc danh định 45°, bề rộng tại khoảng cách d là
`W = 2*d*tan(22.5°) ≈ 0.828*d`.

Nếu nhìn thẳng xuống từ cao 1.9 m:

| Mặt phẳng minh họa | Khoảng cách từ cảm biến | Bề rộng danh định |
| --- | ---: | ---: |
| Sàn | 1.9 m | 1.57 m |
| Tầm vai giả định 1.4 m | 0.5 m | 0.41 m |
| Đỉnh đầu giả định 1.7 m | 0.2 m | 0.17 m |

Như vậy phủ được sàn không có nghĩa phủ đủ bề rộng cửa ở tầm người. Muốn phủ
0.8 m ở mặt phẳng đầu cao 1.7 m bằng bố trí nhìn thẳng xuống, hình học lý tưởng
đòi hỏi độ cao ít nhất khoảng 2.67 m, chưa tính mép vùng nhìn và sai số lắp.
Các con số là ước tính hình học, không phải bảo đảm phát hiện.

Nguồn góc nhìn: [ST VL53L8CX datasheet, bảng FoV](https://www.st.com/resource/en/datasheet/vl53l8cx.pdf).

## Phương án thử hiện tại: bên hông cửa

- Cố định cảm biến bên hông khung cửa, cao khoảng 1.1 m so với sàn.
- Mặt đo nhìn ngang qua lối đi, sang khung/tường phía đối diện.
- Giữ cửa mở cố định trong phép thử, tránh để cánh cửa chạy qua vùng đo.
- Di chuyển ESP32-S3 cùng cảm biến, giữ dây I²C ngắn; giữ nguyên chân SDA8/SCL9.
- Lấy lại nền khi lối đi trống sau mỗi lần đổi vị trí/góc.

Nhìn từ trên xuống (bố trí khái niệm):

```text
                 TRONG PHÒNG
                      ↑
             luồng người đi qua
                      │
   VL53L8CX  ────────► │  khung/tường đối diện
   bên hông           │
              <--- 0.8 m --->
                      │
                 NGOÀI PHÒNG
```

Mũi tên ngang là hướng nhìn của cảm biến. Luồng người đi vuông góc hướng nhìn.
Cần xác định hướng tăng chỉ số hàng/cột bằng chuyển động thực tế vì ảnh qua
thấu kính bị đảo và board có thể được xoay.

Đây là phương án thử với người lớn đi từng người một. Chưa kiểm định việc
đếm ở vị trí này, kể cả hướng và tốc độ đi. Tại giữa cửa cách cảm biến 0.4 m,
vùng nhìn theo chiều đi chỉ khoảng 0.33 m; tốc độ đang dùng 5 Hz nên bước đầu
cần đi chậm để kiểm tra chuỗi đo. Sau đó mới đánh giá tốc độ lấy mẫu cao hơn.

## Thứ tự tiếp theo

1. Xác nhận đã cố định cảm biến và cửa/lối đi trống.
2. Kết nối USB trên giao diện, lấy nền mới, kiểm tra cảnh trống.
3. Quét tay chậm theo hướng ngoài → trong; xem cụm dịch theo hàng hay cột.
4. Xác định vùng A/B và chiều vào từ phép thử thực tế.
5. Thử một người vào, dừng đủ lâu để vùng đo trống, rồi một người ra.
6. Sau khi kiểm định lượt qua cửa mới khởi tạo số người ban đầu và tính
   `N_phòng = N_ban_đầu + lượt_vào − lượt_ra`.

Nguyên tắc chia bản đồ thành hai vùng để tìm hướng có ví dụ cùng dòng cảm biến
tại [DEPZ ToF direction](https://depz.ai/pl-en/developers/sensors/example-projects/tof-direction).
Đó là tài liệu tham khảo phương pháp; không dùng kết quả của họ làm bằng chứng
độ chính xác của bộ ESP32-S3 + module hiện tại.
