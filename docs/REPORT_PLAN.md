# KẾ HOẠCH VIẾT BÁO CÁO ĐỒ ÁN TỐT NGHIỆP (`REPORT_PLAN.md`)

## 1. Thông tin chung & Quy ước biên soạn

- **Tên đề tài:** THIẾT KẾ VÀ CHẾ TẠO HỆ THỐNG IoT PHÁT HIỆN CHÁY SỚM SỬ DỤNG THUẬT TOÁN KẾT HỢP DỮ LIỆU TỪ NHIỀU CẢM BIẾN
- **Sinh viên thực hiện:** Nguyễn Ngọc Huân (MSSV: 20223988 — K67, Ngành KT Điện tử - Viễn thông, Khoa Điện, Trường Điện – Điện tử, Đại học Bách khoa Hà Nội)
- **Giảng viên hướng dẫn:** TS. Nguyễn Thị Kim Thoa
- **Tệp Word đích (Word 2016):** `docs/DATN_NNH.docx` *(viết từng phần sạch để copy → Paste Keep Text Only vào Word)*
- MỤC TIÊU BÁO CÁO: ÍT NHẤT 70 TRANG, TỐI ĐA 100 trang
- **Nguồn tham khảo chính (chỉ đọc):**
  - Bố cục & văn phong đồ án: `_ref_github/Báo cáo & Slide/datn_nguyentrantien_20222184_.3.07m.pdf`, `_ref_github/Báo cáo & Slide/ĐA phan cung-tham khao 2.pdf`,`_ref_github/Báo cáo & Slide/ĐA phan cung-tham khao 3.pdf`
  - Cơ sở lý thuyết, công thức toán học & trích dẫn khoa học: thư mục `articles/` (Takagi–Sugeno 1985, Breiman 2001, Grinsztajn et al. tabular data, EN 54-5 App Note, các bài báo Fire Detection dùng Fuzzy Logic / Random Forest / ANFIS)
  - Nguồn sự thật kỹ thuật của hệ thống: `docs/DEV_CODING_PLAN.md` (v2.0 Final), `docs/pinmap_verified.md`, `STATE.md`, và mã nguồn thực tế trong `firmware/`, `cloud/`, `tools/`.
  
### Quy tắc nội dung bắt buộc (đã chốt)
1. **Kiến trúc thuật toán mặc định là Hybrid Data Fusion:** Hệ thống sử dụng bộ suy diễn lai (`INFER_HYBRID` = kết hợp song song **Logic mờ Sugeno bậc 0** và **Rừng ngẫu nhiên gọn nhẹ – Lightweight Random Forest / Tree-based TinyML**). Trong Chương 4 và Chương 5, **không tách để so sánh riêng lẻ từng bộ suy diễn Fuzzy hay Random Forest với nhau**; chỉ đánh giá và đối chứng hiệu năng của **thuật toán kết hợp dữ liệu lai (Hybrid)** với **các phương pháp ngưỡng đơn cảm biến truyền thống (`B1` MQ-2, `B2` Nhiệt độ, `B3` Logical OR)** *(cơ chế nhận thức lỗi cảm biến để ngỏ ở Chương 6 làm hạn chế/hướng phát triển)*.
2. **Không đưa các công cụ kiểm thử nội bộ (Unit Test / CTest) vào báo cáo:** Các bài test tự tạo trên PC (`tests/host/test_*.c`, CTest, ASAN/UBSAN...) chỉ phục vụ giai đoạn phát triển và sẽ bị loại bỏ khi hoàn thiện đồ án — **coi như không tồn tại trong báo cáo**. Chương 5 chỉ trình bày kết quả thực nghiệm thực tế trên phần cứng, mạng Zigbee, bộ dữ liệu cháy/nhiễu, hệ thống cảnh báo tại chỗ và Web Dashboard (cùng thông số tài nguyên biên dịch firmware thực tế trên ESP32 nếu cần).
3. **Trung thực số liệu:** Mọi số liệu chưa đo thực tế (`M7b`, `M8e`, `S3-3`) được đánh dấu rõ bằng `[CHỜ SỐ LIỆU THỰC NGHIỆM]` để điền sau khi hoàn tất đo đạc; tuyệt đối không bịa số liệu.
4. **Văn phong trình bày (đã chốt từ Chương 2–4):** Giọng văn kỹ thuật trung dung, rõ ràng, tự nhiên như sinh viên hiểu bài viết lại (không quá hàn lâm hay nhồi nhét mã hex/chi tiết vụn); **giải thích ngắn gọn khái niệm cốt lõi ngay khi nhắc tới** (như Endpoint, ZCL, NDJSON, Topic, QoS...) để người đọc không cần tra cứu ngoài; mỗi công thức toán học đi kèm bảng 2 cột (**Công thức hiển thị | Mã LaTeX**); lưu đồ Chương 4 vẽ **tối giản, đơn sắc nền trắng nét đen**.

---

## 2. Mục lục chi tiết đã chốt (6 Chương)

### Phần mở đầu
- [x] **Lời cam đoan** *(song ngữ Việt – Anh, đã viết)*
- [x] **Lời nói đầu** *(đã viết — cần bổ sung ngắn gọn ý kiến trúc Hybrid mặc định trước khi chốt bản cuối)*
- [x] **Lời cảm ơn** *(tiếng Việt, ngắn gọn — đã viết)*
- [x] **Tóm tắt nội dung đồ án** *(tiếng Việt, khái quát — đã viết)*
- [ ] **Mục lục** *(tự động sinh trong Word 2016)*
- [ ] **Danh mục hình vẽ** *(tổng hợp sau khi hoàn thành Chương 1–5)*
- [ ] **Danh mục bảng biểu** *(tổng hợp sau khi hoàn thành Chương 1–5)*
- [ ] **Danh mục từ viết tắt** *(tổng hợp cuối cùng theo đúng các từ xuất hiện trong báo cáo)*

---

### CHƯƠNG 1. GIỚI THIỆU CHUNG *(Đã chốt)*
- [ ] **1.1. Đặt vấn đề**
  - Thực trạng cháy nổ trong nhà ở, nhà thông minh, kho bãi và cơ sở sản xuất.
  - Hạn chế của hệ thống báo cháy đơn cảm biến truyền thống (trễ với cháy âm ỉ, dễ báo giả trước hơi nước, khói bếp, biến thiên nhiệt).
  - Lý do lựa chọn giải pháp IoT không dây kết hợp dữ liệu đa cảm biến và học máy gọn nhẹ tại biên.
- [ ] **1.2. Mục tiêu, đối tượng và phạm vi đề tài**
  - **1.2.1.** Mục tiêu tổng quát và các mục tiêu cụ thể.
  - **1.2.2.** Đối tượng nghiên cứu và phạm vi ứng dụng.
  - **1.2.3.** Giới hạn của đồ án *(mô hình thử nghiệm 1 nút cảm biến & 1 địa điểm; không chứng nhận tiêu chuẩn thương mại EN 54; cảnh báo tại chỗ là tuyến an toàn chính, đám mây là giám sát bổ trợ; đặc tính ngủ sau 15 phút của Render Free; chưa hỗ trợ OTA)*.
- [ ] **1.3. Phân tích yêu cầu hệ thống**
  - **1.3.1.** Yêu cầu chức năng *(thu thập 4 cảm biến đa phương thức, truyền thông Zigbee 3.0, kết hợp dữ liệu đa cảm biến tại biên, cảnh báo tại chỗ đa mức độ + nút Mute, giám sát thời gian thực Web Dashboard + lưu nhật ký PostgreSQL + Remote Mute)*.
  - **1.3.2.** Yêu cầu phi chức năng *(độ tin cậy & tự phục hồi mạng, hoạt động độc lập khi mất Internet, độ trễ phát hiện & cảnh báo, khởi động an toàn Safe Boot, bảo mật truyền thông TLS/Session, tối ưu tài nguyên Flash/RAM cho vi điều khiển)*.
- [ ] **1.4. Phương pháp nghiên cứu và cấu trúc báo cáo**
- [ ] **1.5. Kết luận chương**

---

### CHƯƠNG 2. CƠ SỞ LÝ THUYẾT *(Đã chốt)*
- [ ] **2.1. Đặc trưng vật lý – hóa học của quá trình cháy sớm**
  - **2.1.1.** Giai đoạn cháy âm ỉ, cháy ngọn lửa và các nguồn nhiễu sinh hoạt (hơi nước, khí nóng máy sấy, hơi dung môi/xịt thơm, ánh sáng đèn/mặt trời).
  - **2.1.2.** Cơ sở phân loại nhiệt theo tiêu chuẩn EN 54-5 (Class A1) *(nguồn: `articles/EN54 Heat Classifications App Note.pdf`)*.
- [ ] **2.2. Tổng quan kiến trúc IoT và các giao thức truyền thông sử dụng**
  - **2.2.1.** Chuẩn mạng không dây công suất thấp IEEE 802.15.4 và Zigbee 3.0 *(kiến trúc ZC/ZR/ZED, ngăn xếp giao thức, ZCL Endpoint/Cluster, bảng so sánh với Wi-Fi, BLE, Thread, LoRa)*.
  - **2.2.2.** Giao thức truyền thông nối tiếp NDJSON, MQTT/TLS và WebSocket *(kiến trúc Publish/Subscribe, các mức QoS, bảo mật TLS, so sánh vai trò từng phân đoạn mạng)*.
- [ ] **2.3. Cơ sở lý thuyết thuật toán kết hợp dữ liệu đa cảm biến (Multi-Sensor Data Fusion)**
  - **2.3.1.** Tiền xử lý tín hiệu và trích xuất đặc trưng *(lọc trung vị 3 mẫu Med3, trung bình trượt MA, hồi quy tuyến tính bình phương tối thiểu OLS tính tốc độ tăng nhiệt $dT/dt$, đường nền thích nghi EMA)*.
  - **2.3.2.** Hệ suy diễn mờ Takagi–Sugeno bậc 0 *(hàm thuộc hình thang, toán tử mờ, luật hợp thành, công thức giải mờ trung bình trọng số — nguồn: Takagi & Sugeno 1985 và bài báo Fuzzy Fire Detection trong `articles/`)*.
  - **2.3.3.** Học máy dựa trên cây quyết định và Rừng ngẫu nhiên gọn nhẹ (Random Forest / Tree-based TinyML) *(cơ sở lý thuyết Random Forest – Breiman 2001, ưu thế của mô hình cây trên dữ liệu dạng bảng ít chiều – Grinsztajn et al., ứng dụng phát hiện cháy sớm đa cảm biến trong `articles/`)*.
  - **2.3.4.** Cơ sở phương pháp kết hợp lai (Hybrid Fusion) giữa tri thức chuyên gia (Logic mờ) và học từ dữ liệu (Rừng ngẫu nhiên).
- [ ] **2.4. Kết luận chương**

---

### CHƯƠNG 3. THIẾT KẾ PHẦN CỨNG *(Đã chốt)*
- [ ] **3.1. Sơ đồ khối phần cứng tổng thể của hệ thống** *(Nút cảm biến `ESP32-H2`, Cổng trung tâm 2 chip `ESP32-H2` + `ESP32 WROOM-32`, khối cảnh báo tại chỗ và khối nguồn)*
- [ ] **3.2. Lựa chọn vi điều khiển và các cảm biến**
  - **3.2.1.** Lựa chọn vi điều khiển (`ESP32-H2 SuperMini` & `ESP32 WROOM-32` — bảng so sánh tiêu chí, thông số kỹ thuật và vai trò trong hệ thống).
  - **3.2.2.** Lựa chọn các cảm biến đa phương thức (`SHT31`, `CCS811` kèm giao diện trừu tượng tương thích `ENS160`, `MQ-2`, `Flame Sensor` — bảng so sánh, nguyên lý đo và lưu ý kỹ thuật).
- [ ] **3.3. Thiết kế phần cứng Nút cảm biến (Sensor Node – ESP32-H2)**
  - **3.3.1.** Khối nguồn liên tục `5V`/`3.3V` và tụ bù dòng khởi động cho bộ đốt nóng `MQ-2` ($470\,\mu\text{F}$); lưu ý cách ly mức điện áp `3.3V` cho bus I²C.
  - **3.3.2.** Khối giao tiếp cảm biến số I²C (`GPIO10` SDA, `GPIO11` SCL, `100 kHz`; `SHT31` `0x44`, `CCS811` `0x5A` với `nWAKE = GND`).
  - **3.3.3.** Khối phối hợp tín hiệu tương tự ADC (`MQ-2 AO` → `GPIO1`, `Flame AO` → `GPIO4`, cầu phân áp `22kΩ/22kΩ` + tụ lọc `100nF`, `ADC_DIV_RATIO = 2.0`; lý do không dùng chân số `FLAME_DO`).
  - **3.3.4.** Sơ đồ nguyên lý và bảng phân bổ chân Nút cảm biến.
- [ ] **3.4. Thiết kế phần cứng Bộ điều khiển trung tâm (Dual-Chip Gateway)**
  - **3.4.1.** Ghép nối hai vi điều khiển `ESP32-H2` (Coordinator) và `ESP32 WROOM-32` (Host) qua UART chéo (`GPIO10/11` $\leftrightarrow$ `GPIO16/17`, trở đệm `220 Ω`, `GND` chung).
  - **3.4.2.** Khối nguồn dự phòng thụ động dùng diode Schottky OR-ing (`5V` adapter chính + `3×AA 4.5V` dự phòng).
  - **3.4.3.** Khối cảnh báo tại chỗ và nút nhấn tương tác *(LED RGB cathode chung `GPIO25/26/27` + trở `220Ω/100Ω/100Ω`, mạch đệm NPN `S8050/2N2222` + diode dập xung `1N4148` điều khiển còi `GPIO4`, nút nhấn Mute `GPIO32` `INPUT_PULLUP`)*.
  - **3.4.4.** Sơ đồ nguyên lý và bảng phân bổ chân Gateway.
- [ ] **3.5. Sản phẩm phần cứng hoàn thiện thực tế** *(`[CHÈN HÌNH]` ảnh mạch lắp ráp Nút cảm biến, Gateway và bố trí thực nghiệm)*
- [ ] **3.6. Kết luận chương**

---

### CHƯƠNG 4. THIẾT KẾ PHẦN MỀM *(Đề mục cơ bản đã chốt — định hướng Hybrid mặc định, bỏ unit test nội bộ)*
- [ ] **4.1. Kiến trúc phần mềm tổng thể và môi trường phát triển**
  - Luồng xử lý dữ liệu đầu-cuối (Node → Zigbee → GW-H2 → UART NDJSON → GW-HOST Hybrid Data Fusion → Cảnh báo tại chỗ & MQTT/TLS → Render Node.js/PostgreSQL → Web Dashboard).
  - Công cụ và nền tảng phát triển (`ESP-IDF v5.5.5`, `esp-zigbee-lib 1.6.8`, FreeRTOS, Python `scikit-learn`, Node.js 20 LTS, PostgreSQL).
- [ ] **4.2. Thiết kế giao thức và định dạng bản tin**
  - **4.2.1.** Ánh xạ Endpoint và Cluster Zigbee 3.0 (`EP10–EP15`, kênh `25`, PAN `0x1A62`, truyền `seq` qua `ApplicationType 0x0100` trên `EP15`, thanh ghi cờ `NODE_FLAG_*`).
  - **4.2.2.** Giao thức UART liên vi điều khiển NDJSON (`proto_ndjson`: 7 loại bản tin `hello/hb/join/leave/rpt/cmd/ack`, bộ ghép dòng chống tràn `256 B`).
  - **4.2.3.** Hợp đồng chủ đề MQTT/TLS (`gw/<gw_id>/telemetry`, `alarm`, `cmd`) và luồng WebSocket bảo mật.
- [ ] **4.3. Thiết kế Firmware các thiết bị nhúng**
  - **4.3.1.** Firmware Nút cảm biến (`node_h2`): tác vụ `sensors` chu kỳ cố định `2 s` (SHT31 CRC-8, khởi động & bù `ENV_DATA` `60 s` cho CCS811, lấy mẫu ADC 16 lần bỏ min/max + hiệu chuẩn đường cong, quản lý warmup); tác vụ `zb_node` với cơ chế tự kết nối lại backoff `5→60 s`.
  - **4.3.2.** Firmware Zigbee Coordinator và cầu nối UART (`gw_h2`): `zb_coord` quản lý bảng ánh xạ `short_addr ↔ IEEE`, `uart_bridge` gom gói `coalesce 300 ms` và phát `heartbeat 2 s`.
  - **4.3.3.** Firmware Gateway trung tâm (`gw_host`): khởi động an toàn Safe Boot (tắt còi/LED ngay đầu `app_main()`), tác vụ `uart_link` giám sát timeout `6 s`/`30 s` và xuất CSV thu mẫu, tác vụ `fusion_task` chạy thư viện `lib_fusion` (mặc định Hybrid), tác vụ `alarm_out` chu kỳ `50 ms` (LED RGB/còi/nút Mute `300 s` tự hủy khi cháy leo thang), tác vụ `net_mqtt` chạy độc lập không chặn cảnh báo nội bộ khi mất Wi-Fi.
- [ ] **4.4. Thiết kế và cài đặt thuật toán Kết hợp dữ liệu đa cảm biến lai (`lib_fusion`)**
  - **4.4.1.** Kiến trúc ba tầng tách rời (C99 thuần, không cấp phát bộ nhớ động Heap, chạy trực tiếp tại biên trên ESP32).
  - **4.4.2.** Tầng 1 – Trích xuất đặc trưng và đường nền thích nghi (`fusion_features`: lọc `Med3`/`MA`, OLS $dT/dt$ cửa sổ `60 s` chống tràn `uint32_t`, đường nền `120 s` + EMA `600 s` đóng băng khi `state != ST_NORMAL`, xử lý `warmup`/`insufficient`, chuẩn hóa `[0, 1]` và tổng hợp kênh khí $G = \max(\text{eCO}_2, \text{TVOC})$).
  - **4.4.3.** Tầng 2 – Bộ suy diễn lai (`INFER_HYBRID`):
    - *Nhánh tri thức chuyên gia – Logic mờ Sugeno bậc 0:* hàm thuộc hình thang `L/M/H/NL`, bảng 15 luật mờ phủ các kịch bản cháy và triệt nhiễu sinh hoạt, công thức giải mờ.
    - *Nhánh học từ dữ liệu – Rừng ngẫu nhiên gọn nhẹ (Lightweight Random Forest / Tree-based TinyML):* quy trình huấn luyện bằng Python `scikit-learn` (`tools/train_tree.py`, chia tập theo phiên đo 60/40 chống rò rỉ dữ liệu, `5–7` cây độ sâu `3–4`), xuất mảng nút tĩnh thuần C99 (`const rf_node_t`) không dùng runtime nặng.
    - *Cơ chế kết hợp lai:* tổng hợp điểm rủi ro song song giữa nhánh học máy và nhánh Logic mờ với trọng số logic mờ cao hơn đóng vai trò chính.
  - **4.4.4.** Tầng 3 – Bộ giám sát quyết định trạng thái (`fusion_decide`: 4 mức `NORMAL/CAUTION/WARNING/FIRE`, ngưỡng `25/50/75`, vùng trễ hysteresis `10`, bộ đếm xác nhận `N_UP=2`/`N_DOWN=5`, chốt `FIRE Latch 60 s`, bảo vệ cứng theo EN 54-5 Class A1 $T \ge 65\,^\circ\text{C} \times 2$).
- [ ] **4.5. Thiết kế phần mềm đám mây và giao diện giám sát Web Dashboard**
  - **4.5.1.** Kiến trúc máy chủ ứng dụng `Node.js/Express` (Render), kết nối EMQX MQTT/TLS và cơ sở dữ liệu `PostgreSQL` (Aiven: 2 bảng `users`, `alarm_logs`).
  - **4.5.2.** Giao diện `Web Dashboard` thời gian thực (đăng nhập cookie `HttpOnly` + HMAC, đồng hồ SVG 6 cảm biến + chỉ số `Risk`, thanh cảnh báo, bảng lịch sử cháy, nút tắt còi từ xa Remote Mute; không lưu thông tin xác thực MQTT trên trình duyệt).
- [ ] **4.6. Kết luận chương**

---

### CHƯƠNG 5. KẾT QUẢ THỰC NGHIỆM VÀ ĐÁNH GIÁ *(Đã chỉnh sửa: bỏ Unit Test nội bộ; tập trung đánh giá Hybrid vs. ngưỡng đơn cảm biến)*
- [ ] **5.1. Mô hình, kịch bản thực nghiệm và tiêu chí đánh giá**
  - Bố trí thí nghiệm, đảm bảo an toàn cháy nổ, quy trình thu thập $\ge 20$ phiên đo thực tế (`tools/log_csv.py`: cháy âm ỉ, cháy ngọn lửa, 4 nhóm nhiễu sinh hoạt hơi nước/máy sấy/xịt thơm/ánh sáng, nền phòng yên tĩnh).
  - Định nghĩa các chỉ số đánh giá (tỷ lệ phát hiện `Recall`, số vụ báo động giả `False Alarms`, trung vị thời gian phát hiện $t_{\text{detect}} = t(\text{WARNING}) - t_{\text{ignite}}$, ma trận nhầm lẫn, phân chia tập huấn luyện/kiểm thử theo phiên đo `60/40` chống rò rỉ dữ liệu) và 3 phương pháp đối chứng ngưỡng đơn cảm biến (`B1` MQ-2, `B2` Nhiệt độ, `B3` Logical OR).
- [ ] **5.2. Kết quả kiểm thử truyền thông mạng không dây Zigbee và chuỗi Gateway**
  - Thời gian gia nhập mạng (`2,87 s`), tỷ lệ mất gói tin trên `1000` bản tin (`0,8%`), thời gian tự phục hồi khi mất nguồn Gateway (`5,6 s` ở bài thử G0 và `16,6 s` – `59,6 s` với cơ chế backoff), kết quả kiểm thử thông tuyến 3 board (`Node-H2 → GW-H2 → GW-HOST`).
- [ ] **5.3. Kết quả kiểm thử thu thập cảm biến và đáp ứng trong các kịch bản môi trường**
  - Đáp ứng thực tế của 4 cảm biến (`SHT31`, `CCS811`, `MQ-2`, `Flame`) và cơ chế bám/đóng băng đường nền thích nghi.
  - Biểu đồ diễn biến tín hiệu chuẩn hóa, điểm rủi ro `risk` và trạng thái cảnh báo của hệ thống Hybrid trong các kịch bản tiêu biểu (cháy âm ỉ, cháy ngọn lửa, hơi nước, máy sấy tóc).
- [ ] **5.4. Đánh giá hiệu năng thuật toán Kết hợp dữ liệu lai (Hybrid) so với phương pháp ngưỡng đơn cảm biến**
  - Bảng so sánh định lượng **Hệ thống Hybrid Data Fusion** với 3 phương pháp ngưỡng đơn cảm biến (`B1`, `B2`, `B3`) trên tập kiểm thử độc lập (`40%` holdout + các phiên chạy độc lập `S3-3`): `Recall`, `False Alarms`, trung vị $t_{\text{detect}}$ và ma trận nhầm lẫn theo từng kịch bản *(đánh dấu `[CHỜ SỐ LIỆU M7b/M8e/S3-3]`)*.
  - Đánh giá chi phí tài nguyên triển khai thuật toán Hybrid trên vi điều khiển `ESP32 WROOM-32` (dung lượng Flash, RAM, thời gian suy diễn tại biên).
- [ ] **5.5. Kết quả kiểm thử tích hợp cảnh báo tại chỗ và Web Dashboard**
  - Đáp ứng đèn LED RGB, còi báo động, nút nhấn tắt âm (`Mute` và tự động bật lại khi mức cảnh báo leo thang), kiểm tra khởi động an toàn Safe Boot.
  - Kết quả đồng bộ MQTT/TLS, độ trễ từ nút cảm biến đến Web Dashboard, ghi nhận lịch sử `alarm_logs` trên PostgreSQL, nút Remote Mute, và kiểm chứng khả năng vận hành độc lập của cảnh báo tại chỗ khi mất kết nối Internet.
- [ ] **5.6. Tổng hợp đánh giá đối chiếu với yêu cầu đề tài** *(bảng đối chiếu kết quả thực nghiệm với từng yêu cầu ở Mục 1.3)*
- [ ] **5.7. Kết luận chương**

---

### CHƯƠNG 6. KẾT LUẬN, HẠN CHẾ VÀ HƯỚNG PHÁT TRIỂN *(Đã chốt)*
- [ ] **6.1. Kết luận chung** *(tổng hợp kết quả đạt được về lý thuyết, phần cứng, firmware, thuật toán Hybrid Data Fusion và thực nghiệm; kiến thức & kỹ năng sinh viên tích lũy)*
- [ ] **6.2. Hạn chế của hệ thống và nguyên nhân**
  - Quy mô thử nghiệm đơn nút, một không gian đo; chưa có chứng nhận tiêu chuẩn thương mại EN 54.
  - Giới hạn điện áp dự phòng `3×AA` qua diode Schottky khi Wi-Fi phát đỉnh trên Gateway.
  - Đặc tính vật lý cảm biến (`MQ-2` cần thời gian sấy nóng và nhạy độ ẩm; `CCS811` nội suy $\text{eCO}_2$ từ TVOC).
  - Giới hạn hạ tầng đám mây miễn phí (Render Free ngủ sau 15 phút với thời gian khởi động lạnh `30–50 s`); chưa tích hợp cập nhật firmware từ xa (OTA).
- [ ] **6.3. Hướng phát triển trong tương lai**
  - Mở rộng mạng Zigbee Mesh nhiều nút cảm biến và nhiều vùng giám sát.
  - Mở rộng tập dữ liệu thực nghiệm thực địa và nghiên cứu mô hình TinyML tự thích nghi.
  - Thiết kế mạch PCB tích hợp hoàn chỉnh và nguồn dự phòng UPS dùng pin Li-ion kèm mạch sạc/tăng áp ổn định.
  - Bổ sung kênh thông báo di động đa phương thức (ứng dụng di động / Zalo / SMS khi mất Wi-Fi) và cơ chế cập nhật OTA.

### Phần cuối
- [ ] **Tài liệu tham khảo** *(đánh số chuẩn IEEE `[1]..[n]`, khớp với các trích dẫn trong toàn báo cáo)*

---

## 3. Lộ trình thực hiện từng bước (Checklist tiến độ)

| Giai đoạn | Phạm vi viết | Trạng thái | Ghi chú / Phụ thuộc |
|---|---|---|---|
| **GĐ 0** | Lời cam đoan, Lời nói đầu, Lời cảm ơn, Tóm tắt, `docs/REPORT_PLAN.md` | **Đang hoàn tất** | Cần chỉnh nhẹ 1 câu trong Lời nói đầu cho khớp Hybrid mặc định |
| **GĐ 1** | **Chương 1. Giới thiệu chung** (`1.1` → `1.5`) | `[ ]` Chờ làm | Làm được ngay |
| **GĐ 2** | **Chương 2. Cơ sở lý thuyết** (`2.1` → `2.4`) | `[ ]` Chờ làm | Đọc trích lọc công thức & trích dẫn từ thư mục `articles/` |
| **GĐ 3** | **Chương 3. Thiết kế phần cứng** (`3.1` → `3.6`) | `[ ]` Chờ làm | Đối chiếu `DEV_CODING_PLAN.md §1`, `pinmap_verified.md`, `config.h`; đánh dấu vị trí chèn sơ đồ & ảnh thật |
| **GĐ 4** | **Chương 4. Thiết kế phần mềm** (`4.1` → `4.6`) | `[ ]` Chờ làm | Đối chiếu trực tiếp mã nguồn `firmware/` & `cloud/`; vẽ lưu đồ thuật toán; cập nhật bảng tham số/cây sau `M8e` |
| **GĐ 5** | **Chương 5. Kết quả thực nghiệm và đánh giá** (`5.1` → `5.7`) | `[ ]` Chờ làm | Đợt 1 viết khung + số liệu Zigbee G0/HIL & Flash đã có; Đợt 2 điền kết quả đo thật `M7b`/`M8e`/`S3-3` |
| **GĐ 6** | **Chương 6** + **Danh mục viết tắt / Hình / Bảng** + **Tài liệu tham khảo (IEEE)** | `[ ]` Chờ làm | Rà soát chéo toàn bộ số liệu, ký hiệu, hình vẽ, bảng biểu trước khi nộp |

---

## 4. Danh sách tài liệu trích dẫn dự kiến (`articles/` & tiêu chuẩn)

*(Sẽ đánh số chính thức `[1]..[n]` theo đúng thứ tự xuất hiện khi viết từ Chương 1 đến Chương 5)*
- T. Takagi & M. Sugeno (1985), *Fuzzy identification of systems and its applications to modeling and control* (`articles/Fuzzy_identification_of_systems_and_its_applications_to_modeling_and_control...pdf`)
- L. Breiman (2001), *Random Forests* (`articles/Random Forest 2001.pdf`)
- L. Grinsztajn et al. (2022), *Why do tree-based models still outperform deep learning on tabular data?* (`articles/Why do tree-based models still outperform deep learning on tabular data.pdf`)
- *A Fire Detection System Using Multi-Sensor Networks Based on Fuzzy Logic in Indoor Scenarios* (`articles/A_Fire_Detection_System_Using_Multi-Sensor_Networks_Based_on_Fuzzy_Logic_in_Indoor_Scenarios.pdf`)
- *EN 54 Heat Classifications Application Note* (`articles/EN54 Heat Classifications App Note.pdf`)
- Các bài báo ứng dụng Random Forest & Multi-Sensor Data Fusion phát hiện cháy trong `articles/` (`PREDICTING_FIRE_ALARMS_USING_MULTI_SENSOR_DATA...pdf`, `Predictive_Analytics_for_Early_Electrical_Fire_Detection_in_IoT_Networks_Using_Random_Forest.pdf`, `Data set and RF.pdf`, `ImprovingANFIS.pdf`, `PIIS2405844023001718.pdf`, `symmetry-10-00615.pdf`)
- Datasheet chính hãng: `ESP32-H2`, `ESP32 WROOM-32`, `SHT31`, `CCS811`, `MQ-2`, chuẩn `IEEE 802.15.4 / Zigbee 3.0`, chuẩn `MQTT 3.1.1 / TLS`.
