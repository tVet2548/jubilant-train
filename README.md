# HyperVM

Ứng dụng chạy máy ảo Android (Container VM) tối ưu cho **HTC U11+ (Snapdragon 835, Adreno 540, Android 9 API 28)** với giao diện **HyperOS / MIUI** (hỗ trợ Dark/Light Mode, song ngữ Tiếng Việt & English).

---

## 1. Kiến trúc dự án

- `tools/` — Bộ tải & vá ROM tự động (`rom_builder.py`, `patches/`) theo chuẩn container (Waydroid/TwoYi/phhusson Treble GSI) và đóng gói `.7z` chống vượt giới hạn 2 GB (`pack_release.py`).
- `.github/workflows/build_hypervm.yml` — GitHub Actions build APK + ROM + `.7z` tự động qua menu chọn `los16`, `los18`, `los19_gapps`.
- `app/src/main/cpp/` — Native Engine C++17 (`vm_engine.cpp`, `graphics_bridge.cpp`, `input_bridge.cpp`, `hwcomposer.virtual.cpp`, `gralloc.virtual.cpp`).
- `app/src/main/java/com/hypervm/` — Ứng dụng Jetpack Compose giao diện HyperOS, cửa sổ nổi (`FloatingVmService`) và thanh công cụ Game Turbo Sidebar.

---

## 2. Cách build nhanh (1 lệnh)

### Cách A: Build trên GitHub Actions (Khuyên dùng)
1. Vào tab **Actions** trên GitHub -> chọn **Build HyperVM & Patched ROM Bundle**.
2. Bấm **Run workflow**, chọn bản ROM muốn build:
   - `los16`: LineageOS 16.0 (Android 9) — nhẹ, ổn định nhất để test lần đầu.
   - `los18`: LineageOS 18.1 (Android 11).
   - `los19_gapps`: LineageOS 19.1 (Android 12L) + MindTheGApps 12.1 + Magisk.
3. Tải file `HyperVM_<profile>_bundle.7z` (hoặc `.7z.001` / `.7z.002`) trong mục Artifacts / Draft Release.

### Cách B: Build trên máy tính (Linux / macOS / Windows)
Yêu cầu: JDK 17, Android SDK 33/34 + NDK 25.2 + CMake 3.22, Python 3.10+, `7z`, `xz`, `simg2img`, `e2fsprogs` (`debugfs`, `mke2fs`).

```bash
chmod +x build_all.sh
./build_all.sh
```

Hoặc trên Windows PowerShell:

```powershell
.\build_all.ps1
```

Toàn bộ kết quả (`HyperVM-debug.apk`, `rootfs_<profile>.img.gz`, `HyperVM_<profile>_bundle.7z*`, `SHA256SUMS.txt`) nằm trong thư mục `dist/`.

---

## 3. Cài đặt lên HTC U11+

1. Giải nén file `.7z` vừa tải (nếu có `.7z.001`, `.7z.002` thì mở file `.7z.001` bằng 7-Zip/ZArchiver).
2. Cài `HyperVM-debug.apk` lên điện thoại HTC U11+ và chép file `rootfs_<profile>.img.gz` vào thư mục `Download/`.
3. Mở **HyperVM**:
   - Bước 1: Chọn ngôn ngữ **Tiếng Việt** hoặc **English**.
<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:d67c585d21ea8003d90658e8187643209e9be51caf8bb22d21173f7df67c259d -->

   - Bước 2: Chạm **Cấp quyền 1 chạm** cho Bộ nhớ và Cửa sổ nổi.

<!-- /coderabbit-ai-generated:v1 -->
<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:dc46408044c32ff5f4ca96d9e74cdb0786c3314f75cd976bca3946da8758639e -->

   - Bước 3: Chọn file `rootfs_<profile>.img.gz` vừa chép -> đợi giải nén xong là có thể bấm **Khởi động**.

## 4. Nhập GSI và kiểm tra màn hình

- Có thể chọn ảnh hệ thống ARM64 ext4 dạng `.img`, `.img.xz` hoặc `.img.gz`. HyperVM đọc được cả ảnh ext4 thường và Android sparse. GSI chỉ cung cấp phân vùng hệ thống, nên việc nhập thành công chưa đảm bảo ảnh tương thích với Android và các HAL của máy ảo.
<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:32ae85ddc75cc669756a1909347a61747cf988b2ddaa5b90e8cb20872782577b -->

- Trong máy ảo, mở thanh công cụ và chọn **Chụp màn hình** để lưu và chia sẻ ảnh PNG ngay khi có khung hình của Android, kể cả lúc đang khởi động.
- HyperVM chạy dưới quyền ứng dụng Android, kể cả khi điện thoại đã root. **Chia sẻ kết nối Internet** cho phép máy ảo dùng mạng hiện có của điện thoại sau khi khởi động lại máy ảo. Tùy chọn này không tạo điểm phát Wi‑Fi trong Android khách.
<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:9bb93c7e69993c45012d872babd4495d36a3b42b6de404e01e742cd7ddc288fe -->

- Workflow **HyperVM ARM64 KVM guest boot** chạy thủ công trên runner ARM64 chuyên dụng, tự quản, mang nhãn `hypervm-kvm`. Runner cần có quyền dùng `/dev/kvm`, ADB kết nối tới một máy Cuttlefish ARM64 dùng riêng (đặt `ANDROID_SERIAL` trong môi trường runner), và thư mục `HYPERVM_TEST_GSI_DIR` chứa `los16.img.xz`, `los18.img.xz` và `los19_gapps.img.xz`. Workflow lưu ảnh PNG và nhật ký nếu máy ảo bị kẹt, và chỉ chạy LineageOS 18/19 sau khi LineageOS 16 báo khởi động xong và có thêm khung hình.

  Chọn `network_expectation=wifi` để yêu cầu Android khách chọn Wi‑Fi làm mạng mặc định và xác nhận có Internet. `report` chỉ lưu trạng thái mạng; `offline` tắt chia sẻ kết nối và yêu cầu không có mạng mặc định. Kiểm tra đọc ConnectivityService trong máy ảo, nên mạng Wi‑Fi của Cuttlefish hoặc của điện thoại chủ không được tính.

<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:2f5bccb62fd4585998dd1137fb59c465971713160162d48b4128e1a0a9ff1c50 -->

  PRoot hiện chỉ cung cấp quyền mở kết nối IP trên mạng máy chủ. Để Android khách tự kết nối Wi‑Fi, cần một backend có thiết bị Wi‑Fi ảo và đường truyền ra mạng máy chủ. Không giả mạo trạng thái Wi‑Fi chỉ bằng tên giao diện hoặc thuộc tính hệ thống.

## 5. Kiểm tra ARM64 bằng mô phỏng phần mềm

Workflow **HyperVM x64 build and checks** chạy kiểm tra Python/C++ và tạo APK ARM64 trên Linux x64. Workflow kiểm tra bộ nạp ARM64 vẫn chạy độc lập trên runner ARM64.

Để kiểm tra Android thật khi không có KVM, dùng một AVD ARM64 dùng riêng với Android Emulator 37.3.10. Cài ảnh hệ thống ARM64 bằng Android SDK, đặt `ANDROID_HOME` và `ANDROID_AVD_HOME`, rồi chạy:

```bash
bash tools/tests/start_arm64_tcg_host.sh hypervm_tcg_api28
```

Trong terminal khác, khi `adb -s emulator-5580 shell getprop sys.boot_completed` trả về `1`:

```bash
ANDROID_SERIAL=emulator-5580 HYPERVM_TEST_APKS=/path/to/apks \
  HYPERVM_GUEST_BOOT_TIMEOUT=420 bash tools/tests/run_android_guest_boot.sh \
  /path/to/rootfs_los16.img.gz /path/to/boot-report
```

Thư mục APK chứa `app-debug.apk` và `app-debug-androidTest.apk`. Nhật ký và ảnh PNG được lấy từ HyperVM chạy dưới UID của ứng dụng. Khởi động xong Android của trình mô phỏng mới là bước chuẩn bị; bài kiểm tra chỉ đạt khi Android khách báo đã khởi động và xuất thêm khung hình.

<!-- /coderabbit-ai-generated:v1 -->

<!-- /coderabbit-ai-generated:v1 -->

<!-- /coderabbit-ai-generated:v1 -->
- Workflow **ARM64 loader and framebuffer smoke test** chạy PRoot cùng bộ nạp trên Linux ARM64 và lưu ảnh kiểm tra trong artifact **arm64-loader-frame**. Để chạy trên máy Linux ARM64 đã có CMake, trình biên dịch C/C++ và header EGL/GLES (`libgles-dev` trên Ubuntu):

  ```bash
  work="$(mktemp -d)"
  bash tools/tests/build_arm64_smoke.sh "$work"
  "$work/hypervm-smoke" "$work/libproot.so" "$work/libproot-loader.so" "$work/guest"
  ```

  Bài kiểm tra dùng dữ liệu ảnh tổng hợp; để xác nhận SurfaceFlinger và giao diện Android, cần chạy APK cùng GSI trên máy Android ARM64 tương thích.


<!-- /coderabbit-ai-generated:v1 -->