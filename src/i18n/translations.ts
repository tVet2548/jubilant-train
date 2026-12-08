import { AppLanguage } from '../types/hypervm';

export interface TranslationStrings {
  appName: string;
  appSubtitle: string;
  navDashboard: string;
  navBootLogs: string;
  navRunner: string;
  navGapps: string;
  navExplorer: string;
  navSettings: string;
  navWorkspace: string;
  navDeviceCheck: string;
  actionImportRom: string;
  actionRunDiagnostics: string;
  actionThemeLight: string;
  actionThemeDark: string;
  hostFreeRam: string;
  hostFreeStorage: string;
  hostRootReady: string;
  hostCompatMode: string;
  hostWifiReady: string;
  hostWifiOffline: string;
  vmSectionTitle: string;
  vmRunning: string;
  vmStopped: string;
  vmStart: string;
  vmOpen: string;
  vmClone: string;
  vmDelete: string;
  vmInstallApk: string;
  vmModGapps: string;
  vmFiles: string;
  vmEmptyTitle: string;
  vmEmptyDesc: string;
  vmGappsInstalled: string;
  vmNonGapps: string;
  vmMagisk: string;
  deleteConfirmTitle: string;
  deleteConfirmDesc: string;
  cancel: string;
  bootLogTitle: string;
  bootLogSubtitle: string;
  bootLogUpload: string;
  bootLogLoadAttached: string;
  bootLogLoadKillSample: string;
  bootLogPasteToggle: string;
  bootLogCopySummary: string;
  bootLogCopied: string;
  bootLogSessionTitle: string;
  bootLogDaemonsTitle: string;
  bootLogFindingsTitle: string;
  bootLogViewerTitle: string;
  bootLogPrimaryTrigger: string;
  bootLogFixApplied: string;
  bootLogJumpToLine: string;
  bootLogCauseLabel: string;
  bootLogFixLabel: string;
  bootLogFilterAll: string;
  bootLogFilterIssues: string;
  runnerTitle: string;
  runnerSubtitle: string;
  runnerTouchHint: string;
  runnerPowerOff: string;
  runnerGameTurbo: string;
  runnerScreenshot: string;
  runnerSendApk: string;
  runnerRotateLock: string;
  runnerQuickLog: string;
  gappsTitle: string;
  gappsSubtitle: string;
  gappsTargetVm: string;
  gappsTargetPkg: string;
  gappsStartMod: string;
  gappsSuccess: string;
  explorerTitle: string;
  explorerSubtitle: string;
  explorerUp: string;
  explorerNewFile: string;
  explorerPathBlocked: string;
  settingsTitle: string;
  settingsSubtitle: string;
  settingsGroupUi: string;
  settingsGroupHardware: string;
  settingsGroupDisplay: string;
  settingsGroupPrivacy: string;
  settingsLanguage: string;
  settingsDarkMode: string;
  settingsBallOpacity: string;
  settingsCpuCores: string;
  settingsRamLimit: string;
  settingsAntiLag: string;
  settingsAntiLagDesc: string;
  settingsResolution: string;
  settingsFps: string;
  settingsGuestRoot: string;
  settingsGuestRootDesc: string;
  settingsSpoofModel: string;
  settingsShareWifi: string;
  settingsShareCamera: string;
  settingsShareMic: string;
  settingsShareGps: string;
  settingsShareClipboard: string;
  workspaceTitle: string;
  workspaceSubtitle: string;
  deviceCheckTitle: string;
  deviceCheckSubtitle: string;
}

export const TRANSLATIONS: Record<AppLanguage, TranslationStrings> = {
  en: {
    appName: 'HyperVM',
    appSubtitle: 'HTC U11+ (Snapdragon 835 / Adreno 540 / Android 9) • Container Hypervisor',
    navDashboard: 'Virtual Spaces',
    navBootLogs: 'Boot Log Analyzer',
    navRunner: 'VM Display & Turbo',
    navGapps: 'MindTheGApps Center',
    navExplorer: 'Container Explorer',
    navSettings: 'Settings',
    navWorkspace: 'Source Workspace',
    navDeviceCheck: 'Device Preflight',
    actionImportRom: 'Import ROM',
    actionRunDiagnostics: 'Analyze Boot Log',
    actionThemeLight: 'Light Mode',
    actionThemeDark: 'Dark Mode',
    hostFreeRam: 'Free Host RAM',
    hostFreeStorage: 'Free Internal Storage',
    hostRootReady: 'Magisk Host Root',
    hostCompatMode: 'PRoot Sandbox Mode',
    hostWifiReady: 'Wi-Fi Bridge Active',
    hostWifiOffline: 'Wi-Fi Offline',
    vmSectionTitle: 'Guest Virtual Machines',
    vmRunning: 'Running',
    vmStopped: 'Stopped',
    vmStart: 'Boot VM',
    vmOpen: 'Open Display',
    vmClone: 'Clone',
    vmDelete: 'Delete',
    vmInstallApk: 'Install APK',
    vmModGapps: 'Mod GApps',
    vmFiles: 'Files',
    vmEmptyTitle: 'No Virtual Machines Yet',
    vmEmptyDesc: 'Import a LineageOS .img.gz or .7z ROM archive to provision an isolated container.',
    vmGappsInstalled: 'GApps',
    vmNonGapps: 'bvN (Non-GApps)',
    vmMagisk: 'Magisk su',
    deleteConfirmTitle: 'Delete Virtual Machine?',
    deleteConfirmDesc: 'This permanently removes the confined container rootfs directory and snapshots:',
    cancel: 'Cancel',
    bootLogTitle: 'Boot Log Summary & Root-Cause Analyzer',
    bootLogSubtitle: 'Parses boot_vm_<id>_latest.log, inspects daemon states, and highlights fatal exec/unshare/GLES lines.',
    bootLogUpload: 'Upload .log File',
    bootLogLoadAttached: 'Load boot_vm_f80a0f3c_latest.log',
    bootLogLoadKillSample: 'Sample: --kill-on-exit EACCES',
    bootLogPasteToggle: 'Edit / Paste Raw Log',
    bootLogCopySummary: 'Copy Summary',
    bootLogCopied: 'Copied',
    bootLogSessionTitle: 'Boot Session Profile',
    bootLogDaemonsTitle: 'Guest Daemon Health Matrix',
    bootLogFindingsTitle: 'Highlighted Root-Cause Findings',
    bootLogViewerTitle: 'Line-by-Line Log Inspector',
    bootLogPrimaryTrigger: 'Primary Failure Line',
    bootLogFixApplied: 'Fixed in Codebase',
    bootLogJumpToLine: 'Jump to Line',
    bootLogCauseLabel: 'Root Cause',
    bootLogFixLabel: 'Applied Fix / Remediation',
    bootLogFilterAll: 'All Lines',
    bootLogFilterIssues: 'Issues Only',
    runnerTitle: 'Virtual Display & Game Turbo',
    runnerSubtitle: 'Interactive hwcomposer.virtual + gralloc.virtual ashmem framebuffer preview',
    runnerTouchHint: 'Tap inside guest display to inject touch events • Drag or toggle HV Turbo ball',
    runnerPowerOff: 'Power Off VM',
    runnerGameTurbo: 'HyperVM Game Turbo',
    runnerScreenshot: 'Capture PNG',
    runnerSendApk: 'Queue APK Install',
    runnerRotateLock: 'Lock Portrait',
    runnerQuickLog: 'Open Boot Log',
    gappsTitle: 'MindTheGApps ARM64 Patcher',
    gappsSubtitle: 'Downloads official MindTheGApps (Android 9 / 11 / 12L) and patches directly into confined VM rootfs.',
    gappsTargetVm: '1. Select Target VM Container',
    gappsTargetPkg: '2. Select ARM64 Package',
    gappsStartMod: 'Download & Mod into Rootfs',
    gappsSuccess: 'Patched Google Play Services & permissions XML into VM rootfs.',
    explorerTitle: 'Confined Container Explorer',
    explorerSubtitle: 'SafeFs traversal-locked rootfs browser inside dataDir/HyperVM/vms/<id>',
    explorerUp: 'Up',
    explorerNewFile: 'Add File',
    explorerPathBlocked: 'Blocked host-escaping path or symlink traversal (SafeFs policy).',
    settingsTitle: 'Hypervisor & Device Settings',
    settingsSubtitle: 'Configure CPU allocation, Anti-Lag zram/swap, RenderEngine GLES, and spoofed identity.',
    settingsGroupUi: 'Appearance & Language',
    settingsGroupHardware: 'CPU & Memory Allocation',
    settingsGroupDisplay: 'Display & Frame Rate',
    settingsGroupPrivacy: 'Privacy, Root & Hardware Bridges',
    settingsLanguage: 'Interface Language',
    settingsDarkMode: 'Dark Theme',
    settingsBallOpacity: 'Floating Turbo Ball Opacity',
    settingsCpuCores: 'Allocated CPU Cores',
    settingsRamLimit: 'Guest RAM Limit',
    settingsAntiLag: 'Anti-Lag 512 MB Swap Buffer',
    settingsAntiLagDesc: 'Maps a confined internal swap file to prevent LMK app kills on 6 GB host RAM.',
    settingsResolution: 'Virtual Display Resolution',
    settingsFps: 'Target Frame Rate',
    settingsGuestRoot: 'Guest Superuser (Magisk su)',
    settingsGuestRootDesc: 'Expose /system/xbin/su inside guest container',
    settingsSpoofModel: 'Spoofed Device Model',
    settingsShareWifi: 'Share Host Wi-Fi (netd + dnsproxyd)',
    settingsShareCamera: 'Camera HAL Bridge',
    settingsShareMic: 'Audio Microphone Bridge',
    settingsShareGps: 'GNSS / GPS Location Bridge',
    settingsShareClipboard: 'Shared Clipboard',
    workspaceTitle: 'HyperVM Source Workspace',
    workspaceSubtitle: 'Read-only confined viewer over C++17 NDK engine, PRoot, Kotlin app, and Python patchers.',
    deviceCheckTitle: 'HTC U11+ Compatibility Preflight',
    deviceCheckSubtitle: 'Verified SELinux non-root PRoot isolation, Binder broker sockets, and Adreno 540 EGL support.',
  },
  vi: {
    appName: 'HyperVM',
    appSubtitle: 'HTC U11+ (Snapdragon 835 / Adreno 540 / Android 9) • Hypervisor Container',
    navDashboard: 'Không gian ảo',
    navBootLogs: 'Phân tích Boot Log',
    navRunner: 'Màn hình VM & Turbo',
    navGapps: 'Trung tâm MindTheGApps',
    navExplorer: 'Trình duyệt Container',
    navSettings: 'Cài đặt',
    navWorkspace: 'Mã nguồn dự án',
    navDeviceCheck: 'Kiểm tra thiết bị',
    actionImportRom: 'Nhập ROM',
    actionRunDiagnostics: 'Phân tích Boot Log',
    actionThemeLight: 'Giao diện Sáng',
    actionThemeDark: 'Giao diện Tối',
    hostFreeRam: 'RAM Host còn trống',
    hostFreeStorage: 'Bộ nhớ trong trống',
    hostRootReady: 'Magisk Host Root',
    hostCompatMode: 'Chế độ PRoot Sandbox',
    hostWifiReady: 'Cầu nối Wi-Fi bật',
    hostWifiOffline: 'Wi-Fi ngoại tuyến',
    vmSectionTitle: 'Danh sách Máy ảo',
    vmRunning: 'Đang chạy',
    vmStopped: 'Đã dừng',
    vmStart: 'Khởi động VM',
    vmOpen: 'Mở màn hình',
    vmClone: 'Nhân bản',
    vmDelete: 'Xóa',
    vmInstallApk: 'Cài APK',
    vmModGapps: 'Mod GApps',
    vmFiles: 'Tệp tin',
    vmEmptyTitle: 'Chưa có máy ảo nào',
    vmEmptyDesc: 'Nhập tệp ROM LineageOS .img.gz hoặc .7z để tạo container cô lập mới.',
    vmGappsInstalled: 'Đã có GApps',
    vmNonGapps: 'bvN (Không GApps)',
    vmMagisk: 'Magisk su',
    deleteConfirmTitle: 'Xóa máy ảo?',
    deleteConfirmDesc: 'Hành động này sẽ xóa vĩnh viễn thư mục rootfs cô lập và toàn bộ dữ liệu của máy ảo:',
    cancel: 'Hủy',
    bootLogTitle: 'Tóm tắt Boot Log & Phân tích Nguyên nhân Gốc',
    bootLogSubtitle: 'Phân tích boot_vm_<id>_latest.log, theo dõi trạng thái daemon và tô sáng dòng gây lỗi fatal.',
    bootLogUpload: 'Tải lên tệp .log',
    bootLogLoadAttached: 'Mở boot_vm_f80a0f3c_latest.log',
    bootLogLoadKillSample: 'Mẫu: --kill-on-exit EACCES',
    bootLogPasteToggle: 'Sửa / Dán Log thô',
    bootLogCopySummary: 'Sao chép tóm tắt',
    bootLogCopied: 'Đã sao chép',
    bootLogSessionTitle: 'Thông số Phiên Boot',
    bootLogDaemonsTitle: 'Trạng thái Daemon trong Guest',
    bootLogFindingsTitle: 'Các dòng lỗi được tô sáng & Nguyên nhân',
    bootLogViewerTitle: 'Trình soi từng dòng Log',
    bootLogPrimaryTrigger: 'Dòng gây lỗi chính',
    bootLogFixApplied: 'Đã vá trong mã nguồn',
    bootLogJumpToLine: 'Nhảy tới dòng',
    bootLogCauseLabel: 'Nguyên nhân gốc',
    bootLogFixLabel: 'Cách khắc phục đã áp dụng',
    bootLogFilterAll: 'Tất cả dòng',
    bootLogFilterIssues: 'Chỉ hiện lỗi',
    runnerTitle: 'Màn hình ảo & Game Turbo',
    runnerSubtitle: 'Mô phỏng framebuffer hwcomposer.virtual + gralloc.virtual (ashmem)',
    runnerTouchHint: 'Chạm vào màn hình ảo để gửi cảm ứng • Kéo hoặc bấm bóng nổi HV Turbo',
    runnerPowerOff: 'Tắt máy ảo',
    runnerGameTurbo: 'HyperVM Game Turbo',
    runnerScreenshot: 'Chụp ảnh PNG',
    runnerSendApk: 'Cài nhanh APK',
    runnerRotateLock: 'Khóa màn hình dọc',
    runnerQuickLog: 'Mở Boot Log',
    gappsTitle: 'Trình cài MindTheGApps ARM64',
    gappsSubtitle: 'Tải MindTheGApps chính thức (Android 9 / 11 / 12L) và mod trực tiếp vào rootfs cô lập.',
    gappsTargetVm: '1. Chọn máy ảo đích',
    gappsTargetPkg: '2. Chọn gói ARM64 phù hợp',
    gappsStartMod: 'Tải & Mod vào Rootfs',
    gappsSuccess: 'Đã mod Google Play Services và permissions XML vào rootfs máy ảo.',
    explorerTitle: 'Trình duyệt tệp Container cô lập',
    explorerSubtitle: 'Duyệt rootfs an toàn theo chính sách SafeFs bên trong dataDir/HyperVM/vms/<id>',
    explorerUp: 'Lên cấp',
    explorerNewFile: 'Thêm tệp',
    explorerPathBlocked: 'Đã chặn đường dẫn thoát khỏi rootfs hoặc symlink ra host (SafeFs).',
    settingsTitle: 'Cài đặt Hypervisor & Phần cứng',
    settingsSubtitle: 'Điều chỉnh số nhân CPU, bộ đệm chống giật, RenderEngine GLES và định danh thiết bị.',
    settingsGroupUi: 'Giao diện & Ngôn ngữ',
    settingsGroupHardware: 'Phân bổ CPU & RAM',
    settingsGroupDisplay: 'Độ phân giải & FPS',
    settingsGroupPrivacy: 'Quyền riêng tư, Root & Cầu nối',
    settingsLanguage: 'Ngôn ngữ hiển thị',
    settingsDarkMode: 'Giao diện tối',
    settingsBallOpacity: 'Độ mờ bóng nổi Turbo',
    settingsCpuCores: 'Số nhân CPU cấp phát',
    settingsRamLimit: 'Giới hạn RAM máy ảo',
    settingsAntiLag: 'Bộ nhớ đệm chống giật lag (512 MB Swap)',
    settingsAntiLagDesc: 'Dùng một phần bộ nhớ trong làm RAM phụ giúp máy ảo 6 GB ít bị văng app.',
    settingsResolution: 'Độ phân giải màn hình ảo',
    settingsFps: 'Tốc độ khung hình (FPS)',
    settingsGuestRoot: 'Bật Root trong máy ảo (Magisk su)',
    settingsGuestRootDesc: 'Kích hoạt /system/xbin/su bên trong container guest',
    settingsSpoofModel: 'Giả lập tên thiết bị',
    settingsShareWifi: 'Chia sẻ Wi-Fi từ Host (netd + dnsproxyd)',
    settingsShareCamera: 'Cầu nối Camera HAL',
    settingsShareMic: 'Cầu nối Micro thu âm',
    settingsShareGps: 'Cầu nối vị trí GPS',
    settingsShareClipboard: 'Đồng bộ Clipboard',
    workspaceTitle: 'Mã nguồn dự án HyperVM',
    workspaceSubtitle: 'Trình xem mã nguồn an toàn cho NDK C++17, PRoot, ứng dụng Kotlin và script Python.',
    deviceCheckTitle: 'Kiểm tra tương thích HTC U11+',
    deviceCheckSubtitle: 'Xác thực cô lập PRoot không cần root SELinux, Binder broker socket và Adreno 540 EGL.',
  },
};
