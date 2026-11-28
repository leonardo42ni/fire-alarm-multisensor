# ENV — Môi trường build và phiên bản

## Phiên bản yêu cầu

| Hạng mục | Phiên bản | Trạng thái trên máy nghiệm thu |
|---|---|---|
| ESP-IDF | 5.5.5 | Đã cài tại `E:\Espressif\frameworks\esp-idf-v5.5.5`; `idf.py --version` báo `ESP-IDF v5.5.5` |
| Python | 3.11.2 (venv `idf5.5_py3.11_env`) | Đã xác minh; PATH mặc định đang có Python 3.15 của Windows Store (xem lưu ý bên dưới) |
| pyserial | 3.5 | Đã cài trong venv ESP-IDF Python 3.11.2; Python 3.15 mặc định chưa cài |
| CMake | IDF bundled | Đã dùng để build thành công cả 3 firmware |
| Ninja | IDF bundled | Đã dùng để build thành công cả 3 firmware |
| Node.js | 18+ / 20 LTS | Đã xác minh `v18.20.8` qua `nvm` (chạy ổn định cho `cloud/` trên PC); Render dùng Node 20 |

> **pyserial:** dùng Python của venv ESP-IDF để chạy `tools/serial_check.py --port ...`; nếu dùng Python 3.15 mặc định, cài thêm `python -m pip install "pyserial>=3.5"`.

## Cài ESP-IDF 5.5.x trên Windows (PowerShell)

```powershell
New-Item -ItemType Directory -Force -Path $HOME\esp | Out-Null
git clone -b v5.5.5 --recursive https://github.com/espressif/esp-idf.git $HOME\esp\esp-idf
Set-Location $HOME\esp\esp-idf
.\install.ps1 esp32,esp32h2
```

Máy nghiệm thu hiện tại cài bằng ESP-IDF Installer tại `E:\Espressif\frameworks\esp-idf-v5.5.5`
(với `IDF_TOOLS_PATH=E:\Espressif`), venv Python là `E:\Espressif\python_env\idf5.5_py3.11_env`.

Nạp môi trường cho mỗi phiên làm việc:

```powershell
$env:PATH = "E:\Espressif\python_env\idf5.5_py3.11_env\Scripts;E:\Espressif\tools\idf-python\3.11.2;" + $env:PATH
Remove-Item Env:IDF_TARGET -ErrorAction SilentlyContinue
. E:\Espressif\frameworks\esp-idf-v5.5.5\export.ps1
idf.py --version
```

> **Lưu ý Python 3.11 vs 3.15:** `export.ps1` chọn venv theo `python` đầu tiên trong `PATH`.
> Nếu `PATH` trỏ tới Python 3.15 (Windows Store) trong khi venv đã cài là `idf5.5_py3.11_env`,
> export sẽ báo `ESP-IDF Python virtual environment "...idf5.5_py3.15_env..." not found`.
> Đưa `...\idf5.5_py3.11_env\Scripts` lên đầu `PATH` để `python` có sẵn `click`, sau đó tới
> Python đi kèm IDF. Nếu shell đang có sẵn `IDF_TARGET` (ví dụ `esp32`), phải xóa trước khi build
> vì mỗi project tự khai báo target riêng trong `sdkconfig.defaults`.

## Build

Build cả 3 firmware (sau khi đã export môi trường ở mục trên):

```powershell
.\tools\build_all.ps1
```

`build_all.ps1` tự đưa venv Python lên đầu `PATH` và tự bỏ biến `IDF_TARGET` toàn cục trước khi build.

Build riêng từng project:

```powershell
idf.py -C firmware/node_h2 build
idf.py -C firmware/gw_h2 build
idf.py -C firmware/gw_host build
```

Target được khai báo trong `sdkconfig.defaults`:

| Project | Target |
|---|---|
| `firmware/node_h2` | `esp32h2` |
| `firmware/gw_h2` | `esp32h2` |
| `firmware/gw_host` | `esp32` |

Nếu cần đặt lại target:

```powershell
idf.py -C firmware/node_h2 set-target esp32h2
idf.py -C firmware/gw_h2 set-target esp32h2
idf.py -C firmware/gw_host set-target esp32
```

## Nạp và giám sát

```powershell
idf.py -C firmware/node_h2 -p COMx flash monitor
idf.py -C firmware/gw_h2 -p COMy flash monitor
idf.py -C firmware/gw_host -p COMz flash monitor
```

- Node và GW-H2 dùng console USB-Serial-JTAG.
- GW-HOST dùng UART0 qua cầu USB của DevKit.
- UART giao thức chỉ chứa NDJSON: GW-H2 dùng UART1 (GPIO10/11), GW-HOST dùng UART2 (GPIO16/17).

## Kiểm thử trên PC

```powershell
cmake -S tests/host -B build_host
cmake --build build_host
ctest --test-dir build_host --output-on-failure
```

## Git remote / GitHub

Repo public hiện tại:

```text
origin  https://github.com/leonardo42ni/fire-alarm-multisensor.git
```

Thiết lập và kiểm tra:

```powershell
git remote -v
git push -u origin master
git push origin --tags
```

- Xác thực HTTPS qua Git Credential Manager (mặc định của Git for Windows).
- Không commit/push `secrets.h`, `.env`, `build/`, `build_host/`, `managed_components/`.
- Tag Phase được đẩy riêng bằng `git push origin --tags`.
- Nếu đổi tên repo: `git remote set-url origin <url-moi>`.

## Ghi chú

- Không dùng PlatformIO cho firmware.
- Ghim phiên bản `esp-zigbee-lib`/`esp-zboss-lib` trong `dependencies.lock` và commit file đó khi bắt đầu dùng Component Manager.

## Cloud Free-Tier Limits (S3-2a / §6.3)

| Dịch vụ | Giới hạn Free Tier (cần xác minh trên console khi cấp phát) | Ghi chú cấu hình trong dự án |
|---|---|---|
| **EMQX Cloud Serverless** | 1M session-minutes/tháng, 1 GB traffic/tháng, tối đa 1.000 kết nối, hỗ trợ TLS 8883 (Public CA khớp `esp_crt_bundle_attach`); gói Free UI không mở ACL chi tiết theo topic | Kiến trúc tối giản dùng session chuẩn (`clean=true`), 3 topic (`gw/<gw_id>/{telemetry,alarm,cmd}`), tách riêng tài khoản `gw-01` & `backend-01`, trình duyệt không giữ credential MQTT |
| **Aiven Cloud PostgreSQL** | 1 GB RAM, 5 GB disk, 1 service free, PostgreSQL SSL + CA (`ca.pem`), giới hạn ~20 connection; service free có thể tự tắt nếu không hoạt động lâu | Dùng `pg` Pool `max: 5` trong `cloud/server.js`, hỗ trợ `DB_CA_CERT` / `DB_CA_CERT_PATH`; chỉ lưu 2 bảng gọn (`users`, `alarm_logs`) |
| **Render Free Web Service** | 512 MB RAM, 0.1 CPU, 750 giờ/tháng, có region Singapore; ngủ đông sau 15 phút không có HTTP request (cold start 30–50 s) | Dùng `app.set('trust proxy', 1)` cho cookie HTTPS; mở URL trước buổi demo để đánh thức server và ghi nhận cold start trong phần Limitations |
