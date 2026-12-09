# Hướng dẫn và chẩn đoán học remote — 06/11/2026

## Quan sát trên bo thật

- ESP32 trả trạng thái `learn_retry`, sự kiện `LEARN_REJECTED/not_ready`, bước `on`, sequence 11. Wizard đã tạm dừng sau lượt chờ 90 giây; bấm remote khi tạm dừng không tạo mẫu đã học.
- Người dùng thử lại một lần POWER sau khi tiếp tục. Bo trả `LEARN_REJECTED/bad_envelope`, bước `on`, sequence 13. Dữ liệu thu bị kiểm tra bao xung từ chối; API cũ chưa có số liệu để xác định chính xác điều kiện nào không đạt.
- Chưa kết luận lỗi do bấm hai lần, cũng chưa coi đây là lỗi API key hoặc mất Wi-Fi.

## Đã sửa ở chatbot

- Khung chuẩn bị hiển thị COOL, quạt AUTO, 25°C và trạng thái tắt trên remote; hiển thị chu trình ON/tăng/tăng/giảm/giảm/quạt/OFF.
- Phân biệt nút Remote đã sẵn sàng/Đã bấm nút trên web với nút POWER trên remote.
- Hiện lý do mẫu bị từ chối và cách xử lý theo lỗi, thay vì thông báo chung.
- Khi đúng bước đang chờ hết giờ, tự hiện Tiếp tục học và dừng biểu thị đang chờ thu.
- Giữ bằng chứng mẫu trước đã được nhận nếu bước kế tiếp bị từ chối hoặc hết giờ; kiểm tra kết quả không tự tạo thêm mẫu.
- Bổ sung hướng dẫn lỡ bấm POWER hai lần; bỏ sự kiện nhấp đúp của nút kiểm tra trên web.

## Bản firmware chẩn đoán

- Thêm thống kê capture có xác thực qua API status: số khoảng xung, tổng thời lượng, xung rất ngắn, khoảng bằng 0, mark dài nhất, overflow, giao thức và số bit giải mã.
- Thống kê của lượt học gần nhất được giữ khi tạm dừng; sự kiện timeout không bị các lần bấm trong lúc tạm dừng thay bằng not_ready.
- Giữ nguyên bộ lọc học, mã phát IR, định dạng hồ sơ và bảng phân vùng. Không nhận nhiễu thành mẫu chỉ để cho wizard đi tiếp.
- Bản nguồn trước thay đổi, build và log nằm ở `D:\hoan datn\IR_Learn_Review_20261106`.

## Kiểm tra phần mềm

- 43 bài Python đạt; kiểm thử C++ đạt, gồm hai lần POWER, giữ mẫu ON đã nhận và phân loại lỗi bao xung.
- Luồng tạo hồ sơ và học trên trình duyệt máy tính/điện thoại đạt. Kiểm tra thêm khung chuẩn bị và tự chuyển sang tạm dừng ở 1440, 390 và 320 px.
- Kết quả nạp/chẩn đoán trên phần cứng được ghi trong diagnosis.json của thư mục review. Tệp này chưa tuyên bố đã sửa xong nguyên nhân vật lý khi chưa đọc được số liệu capture.

## Thu lại đúng nhiệt độ và phản hồi trực tiếp

- Mỗi bước nhiệt độ hiển thị mức trước khi bấm và mức đích: 25→26, 26→27, 27→26, 26→25 theo nhiệt độ thực của phiên học.
- Nếu remote đã ở mức đích nhưng mẫu chưa được nhận, hướng đầu phát khỏi KY-022 để đưa về mức trước đó; sau đó hướng lại và bấm đúng một lần tới mức đích. Không yêu cầu tăng/giảm thêm từ mức đích.
- Có hướng dẫn riêng Remote đã ở mức cần thu? trong bước học.
- Giao diện đọc trạng thái có ngữ cảnh để phản hồi tự động: thấy xung chưa đủ để đánh dấu đã thu đúng mẫu. Bước đã được firmware chấp nhận hiển thị xanh ngay, vẫn chờ người dùng chọn Đã bấm nút trước khi đổi hướng dẫn.
- Dùng mốc capture khi bắt đầu bước để bỏ qua dữ liệu cũ sau khi tiếp tục. Giữ mục tiêu đã đọc trong giao diện khi tạm dừng; nếu chưa có mục tiêu thì yêu cầu tiếp tục để đọc lại, không tự đoán.
- API kiểm tra trực tiếp chỉ đọc trạng thái, không gửi lệnh IR hay tự chấp nhận RAW.
- 46 kiểm thử Python, kiểm thử trình duyệt học cũ, luồng mở đầu và phản hồi trực tiếp/thu lại mức đích trên máy tính và điện thoại đạt. Chưa xác nhận mẫu 26°C trên đầu thu thật trong lần thay đổi web này.

## Thu OFF với nút POWER dùng chung

- Lượt OFF bị từ chối trước đó có `unknown_state`: đã thấy xung nhưng chưa giải mã được trạng thái. Không đủ bằng chứng để kết luận remote gửi ON hoặc lỗi do nút POWER dùng chung.
- Sau khi người dùng đưa remote về BẬT rồi hướng vào KY-022 và bấm POWER một lần để TẮT, bo nhận COOLIX 24 bit: capture sequence 7, raw_count 107, duration_us 104342, không overflow, không xung rất ngắn, semantic true. Wizard báo `PROFILE_LEARNED_SAVED`, sequence 14, và hồ sơ `12` đã có ở ô 1.
- Web bổ sung hướng dẫn trạng thái trước/sau cho ON và OFF. Nếu remote đã TẮT nhưng chưa thu, che đầu phát hoặc hướng khỏi KY-022 để BẬT lại; sau đó hướng vào mắt thu và bấm POWER một lần để TẮT. Hướng dẫn tương tự theo chiều ngược lại cho ON.
- Phản hồi trực tiếp gọi rõ mẫu BẬT/TẮT; thấy xung chưa được coi là đã lưu. Khung OFF không hiển thị các giá trị nhiệt độ/quạt không áp dụng.
- 47 kiểm thử Python, kiểm tra cú pháp JavaScript, kiểm thử trình duyệt phản hồi trực tiếp và chu trình học trên máy tính/điện thoại đạt. Kiểm thử giao thức C++ đạt cho COOLIX, DAIKIN, PANASONIC_AC, GREE, TOSHIBA_AC và LG, gồm OFF.
- Bằng chứng đọc lại hồ sơ và capture nằm trong `IR_Learn_Review_20261106/physical_off_capture.json`. Kết quả này xác nhận học và lưu hồ sơ; phản ứng thực tế của điều hòa khi phát lệnh cần được người dùng quan sát.
