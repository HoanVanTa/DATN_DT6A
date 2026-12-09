# Kiểm tra bản dùng iot_ir_ac_hybrid — 28/10/2026

## Cập nhật bản sửa pairing (revision 2)

- 17 kiểm tra compile-time về trạng thái pair, quyền nhận IR và timeout đều đạt.
- Build cuối thành công: 1.386.502 byte chương trình; 82.660 byte RAM tĩnh.
- Đối chiếu source cuối với snapshot build và marker revision 2 trong binary đạt.
- Bảng phân vùng và vị trí nạp giữ nguyên bản cũ; NVS 20 KB tại 0x9000, app 0x10000.
- 13 file về phát IR, profile/raw store, thân thuật toán pairing, GPIO và build flags
  được kiểm tra SHA-256 còn nguyên. Chỉ sửa điều phối nhận trong sketch, kiểm tra
  trạng thái trong ac_onboarding.h và chẩn đoán HTTP; enum/policy tách sang header riêng.
- node --check web/app.js đạt sau khi thêm hướng dẫn từng bước pair trên giao diện.
- Xem SUA_LOI_PAIR.md. Bản sửa chưa được xác nhận trên phần cứng qua đủ 4 nút remote;
  cần nạp và thử lại. Không tự gửi lệnh IR hoặc xóa dữ liệu profile trong phiên sửa.

## Kết quả bổ sung HTTP trước đó

- Firmware đích: `D:\datn\SmartIR_ESP32S3_Firmware-main\iot_ir_ac_hybrid`.
- So SHA-256 với bản sao trước khi sửa: 26 file gốc ngoài sketch chính giữ nguyên,
  gồm driver IR, config.h, chân GPIO, pairing/profile/raw store và build_opt.h.
- Build thành công bằng Arduino CLI, ESP32 core 3.3.12, FQBN giống bản build cũ:
  ESP32-S3, PSRAM opi, flash qio 16 MB, partition app3M_fat9M_16MB, USB hwcdc.
  Chương trình 1.385.290 byte; RAM tĩnh 82.652 byte. Chưa đo heap khi chạy trên bo.
- Bảng phân vùng CSV giữ nguyên byte so với bản build cũ. Kiểm tra partition binary
  và flash_args: app nạp đúng 0x10000, NVS 20 KB tại 0x9000, không chồng lấn,
  nằm trong flash 16 MB. Không áp dụng bảng NVS 256 KB của bản standalone trước.
- 20 bài Python unittest đạt. Bao gồm protocol hybrid, chặn firmware standalone,
  không gửi lại lệnh khi mất phản hồi, ID/boot correlation, trạng thái chưa biết,
  giới hạn/phủ định, không gửi học lại qua HTTP và chặn hai server cùng cổng.
- Python py_compile và node --check web/app.js đạt.
- Giao diện đã thử trên trình duyệt: lời chào/profile hybrid, đặt 26°C mô phỏng,
  mục Profile điều hòa thay vì yêu cầu học lại. Không có lỗi/warning JavaScript.
- Máy chủ local khởi động lại với bản mới, trả firmware ID hybrid; chỉ một phiên
  được phép lắng nghe localhost:8000. Key riêng đã lưu đồng bộ giữa PC và firmware,
  không in ra log/trình duyệt.

Ảnh chat-hybrid-preview.jpg là **MÔ PHỎNG**. Chưa nạp firmware lên bo, chưa kiểm tra
HTTP/IR đồng thời trên phần cứng hoặc xác nhận phản hồi điều hòa thật.
Source config.h hiện vẫn có Wi-Fi mẫu; cần điền thông số thật trước khi nạp.
Giữ Erase All Flash Disabled và Partition Scheme cũ để giữ NVS.

Bản standalone trước và kết quả cũ lưu ở docs/*STANDALONE_V1*. Không dùng firmware
AC_Chat_S3 của bản đó cho đồ án hiện tại.
