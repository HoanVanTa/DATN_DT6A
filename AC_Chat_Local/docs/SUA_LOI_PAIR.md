# Bản sửa pair — 28/10/2026

Log chỉ dừng ở `listen ready` chưa xác nhận thu được mã ON. Các dòng TX pw_on
trước một lần reboot cũng không chứng minh lần pair sau reboot đã thành công.

Đã sửa trong project gốc:
`D:\datn\SmartIR_ESP32S3_Firmware-main\iot_ir_ac_hybrid`.

- Chỉ phần pairing lấy khung IR khi pair đang chạy. Tạm ngừng phần đồng bộ remote
  để không lấy mất khung của pairing; khi learn một slot cũng áp dụng quyền nhận riêng.
- `kFailed` là trạng thái đã kết thúc, không bị giữ như “đang pair” nữa.
- `pair` hủy phiên learn slot còn chờ; không cho bắt đầu learn slot trong lúc pair.
- Learn slot hết hạn sau 60 giây, không chặn điều khiển vô thời hạn.
- Serial `cancel` thoát pair/learn, mở lại mắt thu, không gọi xóa profile/NVS.
- API revision 2 trả pairing_phase và pairing_failed; lỗi pair và lỗi learn được tách.
- API trả ir_rx_enabled/ir_rx_muted. Serial status in phase/active/RX/muted và
  learn pending để phân biệt chờ remote, thất bại và mắt thu đang tắt/bị mute.
- Giao diện mục Profile điều hòa chỉ bước chờ ON → TEMP UP → TEMP DOWN → OFF.

17 kiểm tra compile-time trong tests/pairing_state_compile.cpp kiểm tra các trạng
thái kết thúc/đang học, quyền nhận IR và timeout qua thời điểm millis quay vòng.
Không thay hàm phát IR, chân GPIO, định dạng profile, namespace NVS hay partition.

Build cuối thành công: 1.386.502 byte chương trình, 82.660 byte RAM tĩnh.
Snapshot source khớp bản build; binary có marker revision 2. Bảng phân vùng
đã kiểm tra giữ nguyên bản trước (NVS 0x9000, app 0x10000).

## Chạy bản sửa

1. Mở sketch gốc, Upload với board/flash/PSRAM/partition đang dùng.
   Giữ Erase All Flash Disabled.
2. Serial 115200, nhấn RESET và tìm dòng `[CHAT] pair-fix 2` để biết đúng bản mới.
3. Nhập `cancel`, rồi `pair`. Chờ `listen ready` / Step 1.
4. Chĩa remote gốc vào mắt thu. Bấm ON một lần, chờ Step 2, tăng nhiệt độ một lần,
   chờ Step 3, giảm một lần, chờ Step 4, bấm OFF một lần. Không bấm dồn/giữ nút.
5. Chờ `raw fallback OK` hoặc `detected`. Hướng LED ESP32 vào điều hòa,
   thử Serial `power on`, sau đó `power off` trước khi thử chatbot bật lại.
6. Nhấn F5 trên chatbot. Khi đang pair, mục Profile hiển thị bước đang chờ.

Nếu vẫn không có `captured POWER ON` sau khi bấm ON, cần kiểm tra tiếp đường nhận
IR/log trên bo. Build và kiểm tra logic không thay thế thử remote trên phần cứng.

Bản sao trước khi sửa nằm tại
`D:\hoan datn\AC_Chat_Local\backups\hybrid_before_pair_fix_20261028`.
