# Hiểu lệnh và điều khiển theo từng hồ sơ remote

## Câu lệnh

Chat nhận các phần của yêu cầu thay vì chỉ một thứ tự từ cố định: động từ, thiết bị, các từ “về/ở/mức/nhiệt độ”, số và đơn vị. Nhận số viết bằng chữ, không dấu và các từ lịch sự.

- “Chỉnh về mức 28”, “chỉnh về nhiệt độ mức 28”, “đặt nhiệt độ điều hòa ở mức 28”, “mình muốn đặt hai mươi tám độ” đều là một yêu cầu đặt 28°C.
- “Giảm xuống mức 18” là mức đích; “giảm bớt hai độ” là thay đổi tương đối. Không dùng số nhiệt độ được người dùng kể trong câu để ghi đè trạng thái ESP32.
- “Tôi muốn giảm nhiệt độ 17” được hiểu là đặt mục tiêu 17°C; “chỉnh về 23” đặt thẳng mục tiêu 23°C. Số 16–30 không kèm từ chỉ lượng tăng/giảm như “thêm/bớt/đi” được xem là mức đích trong cách nói này. Các mức 1–5 vẫn là thay đổi tương đối. Mức đích tiếp tục được kiểm tra theo giới hạn hồ sơ trước khi phát.
- “Bật điều hòa và đặt 28” là một lệnh nhiệt độ có yêu cầu bật làm mát, không tách thành hai lần phát.
- “Quạt về mức vừa”, “quạt số 1”, “quạt Auto” chọn mức quạt tương ứng. Câu “tăng quạt” chưa có mức đích sẽ được hỏi rõ.
- Câu phủ định, điều kiện, nhiều mục tiêu hoặc giá trị không hợp lệ không được suy thành lệnh phát IR. Câu “nóng quá” cần người dùng nêu mức đích hoặc số độ muốn thay đổi.

Chat chạy local, không cần thêm khóa API AI. Phạm vi hiện tại là COOL, nhiệt độ nguyên, bốn nhóm tốc độ quạt và bật/tắt; không suy ra các chức năng chưa triển khai như hẹn giờ, HEAT, DRY hay chế độ tự động theo số người.

## Cùng một câu, xử lý theo hồ sơ

Luồng chung: câu nhập → `Command` → kiểm tra `capabilities` của hồ sơ → bộ lập kế hoạch trên ESP32 → bộ phát của giao thức hoặc mẫu RAW. Python kiểm tra trước để giải thích dễ hiểu; ESP32 vẫn là nơi quyết định cuối cùng trước khi phát.

| Loại hồ sơ | Xử lý |
| --- | --- |
| Giao thức đã nhận dạng | Tạo mã mức nhiệt/quạt trong giới hạn của giao thức/model, giữ các tham số còn lại theo bộ lập kế hoạch. Không buộc học đủ từng nhiệt độ. |
| COOLIX đo được | Giữ thời gian xung đo từ remote; dùng phần gói đã kiểm tra hợp lệ cho mã tạo mới hoặc phát lại ON/OFF. Đây là xử lý riêng của COOLIX. |
| RAW | Chỉ phát lại tổ hợp đã thu và gán nhãn; không ghép bit nhiệt độ/quạt hay suy ra mã mới. Yêu cầu thiếu mẫu được báo trước, kèm các tổ hợp đang có. |
| Giao thức cần trạng thái POWER trước đó | Yêu cầu đồng bộ trạng thái thực trước khi mã hóa khi chưa biết. Không tự thử lặp POWER. |

`GET /api/status` bổ sung `capabilities`: backend, protocol/model, nhiệt độ tối thiểu/tối đa, mặt nạ quạt, quy tắc POWER, cấu hình sóng mang RAW, baseline và danh sách trạng thái RAW. Firmware cũ chưa cung cấp trường này vẫn kiểm tra ở bộ lập kế hoạch; phía Python không tự đoán khả năng khi thiếu dữ liệu.

Người dùng có thể nhập “Máy đang bật”, “Máy vẫn đang bật”, “Máy đang tắt” để đồng bộ trạng thái quan sát. Bước này không phát IR và không tự gửi lại lệnh. Ngữ cảnh boot/bước hiện tại được kiểm tra để tránh đồng bộ từ câu trả lời cũ.

## OFF và chẩn đoán

Log trước thay đổi ghi ba yêu cầu Tắt ở 00:28:22, 00:28:27 và 00:28:32 ngày 07/11/2026, đều có phản hồi phát IR. Đây không phải ba lần nhấp bị chatbot bỏ qua.

Hồ sơ `12`, ô 1, là `coolix_measured`, OFF `B27BE0`. Mẫu OFF có 107 khoảng xung: 99 khoảng đầu là gói đầy đủ, sau đó là gap và phần lặp bị cắt. Nhánh cũ chỉ dùng mẫu OFF nguyên dạng khi đủ 199 khoảng; trường hợp này được dựng từ mẫu ON.

Bản sửa dùng gói OFF đầu đã kiểm tra mã và parity, giữ timing của chính mẫu OFF, dựng phần lặp COOLIX đúng cấu trúc và bỏ đuôi bị cắt. Mẫu 199 khoảng có hai gói hợp lệ được giữ nguyên. Không tăng số yêu cầu HTTP hay lặp lại nút POWER ba lần. Quy tắc 99/199 chỉ áp dụng COOLIX, không áp dụng RAW hay các giao thức khác.

API bổ sung `tx` để đọc lần phát gần nhất: số thứ tự, nhánh phát, giao thức, mã COOLIX, số khoảng xung/số gói, sóng mang/duty và kết quả hàm phát. Đây là thông tin của bộ phát, không phải phản hồi xác nhận từ điều hòa.

## Hoạt động khi Serial Monitor đóng

Sau bản nạp đầu, lệnh ON đã được bộ phát thực hiện nhưng HTTP bị chậm. Mở USB để đọc log khôi phục API với cùng boot ID; `tx` báo một lệnh `coolix_learned_on` hoàn tất. Arduino HWCDC dùng timeout ghi 100 ms, có thể cộng dồn theo các lệnh in khi host USB không đọc dữ liệu, làm chậm vòng xử lý HTTP.

Bản cuối đặt timeout ghi USB CDC bằng 0: log chẩn đoán không được giữ vòng điều khiển khi bộ đệm đầy. Không sửa thư viện Arduino toàn cục. Kiểm tra trên bo với Serial Monitor đóng: 16 lần phát sự kiện UI bằng hủy một wizard đang không hoạt động, mọi phản hồi 0,0253–0,0535 giây; không phát IR (`tx.sequence = 0`), hồ sơ `12` còn nguyên. Bằng chứng trong `usb_closed_stress.json`.

Kiểm tra cuối: 60 bài Python đạt; trình duyệt máy tính/điện thoại đạt, gồm chuỗi 17→23; kiểm thử C++ đạt, gồm mẫu OFF bị cắt, bảy chu trình học giao thức và điều phối bộ phát của 60 mẫu model với mức tối thiểu phù hợp rồi 23°C. Các kiểm thử bộ phát này chạy trên phần mềm; người dùng sẽ tự kiểm tra phản ứng điều hòa và OFF một lần sau khi hoàn tất cập nhật.

Mẫu vật lý và log trước thay đổi nằm trong `D:\hoan datn\IR_Chat_Review_20261107`. Nguồn được sao lưu; schema hồ sơ, khóa API, NVS và bảng phân vùng không đổi.

## Nền tảng cho đếm người

Module đếm người sau này cần gửi mục tiêu qua cùng lớp kiểm tra hồ sơ và bộ lập kế hoạch. Với RAW, chỉ được chọn trong các tổ hợp có sẵn; với giao thức đã nhận dạng, phải tuân thủ giới hạn nhiệt/quạt và quy tắc POWER. Không gửi thẳng mã IR riêng để bỏ qua các điều kiện này.

Trạng thái yêu cầu và trạng thái máy quan sát là hai nguồn khác nhau. Chưa có cảm biến phản hồi từ điều hòa thì việc bộ phát báo thành công chưa đủ để kết luận máy đã bật/tắt. Điều phối Auto/Manual, ưu tiên thao tác người dùng, thời gian chờ và điều kiện theo số người chưa được triển khai trong thay đổi này. Quạt Auto chỉ là tốc độ quạt tự động.
