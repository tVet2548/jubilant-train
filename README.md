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
   - Bước 2: Chạm **Cấp quyền 1 chạm** cho Bộ nhớ, Cửa sổ nổi (và xác nhận quyền Root Magisk nếu máy đã root).
   - Bước 3: Chọn file `rootfs_<profile>.img.gz` vừa chép -> đợi giải nén xong là có thể bấm **Khởi động**.