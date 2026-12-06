# HYPERVM — AGENT EXECUTION & ARCHITECTURE SEAL (NIÊM PHONG KỸ THUẬT)

## 1. QUY TẮC SINH CODE & KHÔNG CẮT XÉN
- **Cấm tuyệt đối** dùng placeholder như `// TODO`, `// implement later`, `/* ... */` hay rút gọn hàm. Mọi file được tạo ra phải có đầy đủ mã nguồn hoàn chỉnh, sẵn sàng biên dịch.
- **Chia đợt sinh file theo thứ tự:** Hoàn thành dứt điểm từng module theo đúng thứ tự:
  1. `tools/` (Python ROM Builder + Patcher + Packaging `.7z`)
  2. `.github/workflows/` (GitHub Actions)
  3. `app/src/main/cpp/` (Native C++ NDK Engine + Graphics/Input Shim)
  4. `app/src/main/res/` & `app/src/main/java/` (UI HyperOS/MIUI + Đa ngôn ngữ Anh/Việt)
  5. `build_all.sh`, `build_all.ps1`, `README.md`

## 2. KỶ LUẬT NGHIÊN CỨU & PATCH ROM (CHỐNG BOOTLOOP TUYỆT ĐỐI)
- **Trước khi viết code patch ROM**, Agent BẮT BUỘC dùng công cụ tìm kiếm / đọc tài liệu thực tế về:
  - Cơ chế container Android trên Android (`TwoYi`, `VMOS`, `Anbox`, `Waydroid` init & binder isolation).
  - Các bản vá `phhusson` Treble GSI (`treble_experimentations`) và `MindTheGApps` permissions.
- **NGHIÊM CẤM PATCH LUNG TUNG:**
  - **KHÔNG** xóa bừa các thư viện lõi trong `/system/lib64/` (`libc.so`, `libart.so`, `libandroid_runtime.so`, `libsurfaceflinger.so`, `libbinder.so`).
  - **KHÔNG** sửa đổi cấu trúc bytecode của `framework.jar` hay `services.jar` bằng `smali/baksmali` nếu không có mục đích xác thực (vì chỉ cần lệch 1 thanh ghi DEX sẽ làm `system_server` crash ngay khi boot). Thay vào đó, hãy dùng cơ chế chuẩn của Android: **overlay `build.prop`**, **rc override**, **mock HAL (`hwcomposer`/`gralloc`)** và **binder namespace isolation**.
  - **BẮT BUỘC** giữ nguyên quyền thực thi (`chmod 0755` / `0750` / `0644`) và SELinux/UID/GID thông qua file `permissions.manifest` để `/init` và `/system/bin/app_process64` chạy được ngay lần đầu.

## 3. QUY CHUẨN ĐÓNG GÓI XUẤT BẢN (`.7z` & GITHUB RELEASE LIMIT)
- Toàn bộ sản phẩm đầu ra trong `dist/` gồm `HyperVM-debug.apk` và `rootfs_<profile>.img.gz` (hoặc `.tar.gz`) phải được nén chung thành gói `.7z` mức nén cao (`7z a -t7z -mx=7`).
- **Tự động chống vượt giới hạn 2GB của GitHub Release:** Script đóng gói phải tự kiểm tra dung lượng file `.7z` đầu ra; nếu vượt quá `1900 MB` (`1.9 GB`), tự động dùng tham số `-v1900m` của `7z` để chia nhỏ thành `.7z.001`, `.7z.002` đảm bảo upload lên GitHub Release không bao giờ bị lỗi giới hạn dung lượng.

## 4. QUY CHUẨN NGÔN NGỮ & UI (COMMON SENSE)
- Toàn bộ chuỗi hiển thị cho người dùng cuối phải có đủ 2 bản `values/strings.xml` (English) và `values-vi/strings.xml` (Tiếng Việt).
- Văn phong tự nhiên, đời thường, dễ hiểu cho người dùng phổ thông; tuyệt đối tránh từ ngữ hàn lâm khó hiểu trên giao diện.
- có 
