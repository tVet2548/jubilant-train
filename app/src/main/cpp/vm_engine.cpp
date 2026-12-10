#include "vm_engine.h"
#include "seccomp_policy.h"

#include <android/log.h>
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <limits.h>
#include <sched.h>
#include <signal.h>
#include <sstream>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#define LOG_TAG "HyperVM-Engine"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace hypervm {

namespace {

uint64_t EpochSeconds() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now().time_since_epoch()
        ).count()
    );
}

std::string FormatTimestamp() {
    struct timeval tv {};
    gettimeofday(&tv, nullptr);
    struct tm tm_now {};
    localtime_r(&tv.tv_sec, &tm_now);
    char buf[40];
    std::snprintf(
        buf,
        sizeof(buf),
        "%04d-%02d-%02d %02d:%02d:%02d.%03ld",
        tm_now.tm_year + 1900,
        tm_now.tm_mon + 1,
        tm_now.tm_mday,
        tm_now.tm_hour,
        tm_now.tm_min,
        tm_now.tm_sec,
        static_cast<long>(tv.tv_usec / 1000)
    );
    return std::string(buf);
}

std::string NormalizeSlashes(const std::string& path) {
    std::string out;
    out.reserve(path.size());
    bool prev_slash = false;
    for (char c : path) {
        if (c == '/') {
            if (!prev_slash) out.push_back(c);
            prev_slash = true;
        } else {
            out.push_back(c);
            prev_slash = false;
        }
    }
    while (out.size() > 1 && out.back() == '/') {
        out.pop_back();
    }
    return out;
}

bool HasDotDotSegment(const std::string& path) {
    if (path.find('\0') != std::string::npos) return true;
    std::stringstream ss(path);
    std::string seg;
    while (std::getline(ss, seg, '/')) {
        if (seg == "..") return true;
    }
    return false;
}

bool ContainsShellMeta(const std::string& s) {
    for (unsigned char ch : s) {
        if (ch < 0x20 || ch == 0x7f) return true;
        switch (ch) {
            case ' ':
            case '\t':
            case '\'':
            case '"':
            case '`':
            case '$':
            case ';':
            case '&':
            case '|':
            case '<':
            case '>':
            case '(':
            case ')':
            case '{':
            case '}':
            case '\\':
            case '*':
            case '?':
            case '[':
            case ']':
            case '!':
            case '#':
            case '~':
                return true;
            default:
                break;
        }
    }
    return false;
}

std::string SanitizePropValue(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char ch : s) {
        if (ch >= 0x20 && ch < 0x7f && ch != '\n' && ch != '\r') {
            out.push_back(static_cast<char>(ch));
        }
    }
    return out.empty() ? std::string("HyperVM Device") : out;
}

bool IsValidVmId(const std::string& vm_id) {
    if (vm_id.empty() || vm_id.size() > 64) return false;
    if (vm_id.find("..") != std::string::npos) return false;
    const unsigned char c0 = static_cast<unsigned char>(vm_id.front());
    if (!((c0 >= 'A' && c0 <= 'Z') || (c0 >= 'a' && c0 <= 'z') || (c0 >= '0' && c0 <= '9'))) {
        return false;
    }
    for (unsigned char ch : vm_id) {
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
              (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-')) {
            return false;
        }
    }
    return true;
}

bool IsForbiddenHostPath(const std::string& raw_path) {
    const std::string norm = NormalizeSlashes(raw_path);
    if (norm.empty() || norm == "/" || norm == "/data") return true;
    static const char* const kForbidden[] = {
        "/sdcard",
        "/storage",
        "/mnt",
        "/data/media",
        "/data/local/tmp",
        "/system",
        "/vendor",
        "/product",
        "/apex",
        "/oem",
        "/odm",
        "/proc",
        "/sys",
        "/dev",
        "/etc",
        "/sbin",
        "/bin",
    };
    for (const char* prefix : kForbidden) {
        const size_t plen = std::strlen(prefix);
        if (norm == prefix ||
            (norm.size() > plen && norm.compare(0, plen, prefix) == 0 && norm[plen] == '/')) {
            return true;
        }
    }
    return false;
}

bool ContainsConfinedVmMarker(const std::string& norm) {
    const size_t hpos = norm.find("/HyperVM/vms/");
    if (hpos != std::string::npos && hpos + 13 < norm.size()) return true;
    const size_t fpos = norm.find("/files/vms/");
    if (fpos != std::string::npos && fpos + 11 < norm.size()) return true;
    return false;
}

bool IsValidConfinedRootfs(const std::string& rootfs_path) {
    if (rootfs_path.empty() || rootfs_path.front() != '/') return false;
    if (ContainsShellMeta(rootfs_path) || HasDotDotSegment(rootfs_path)) return false;
    const std::string norm = NormalizeSlashes(rootfs_path);
    if (IsForbiddenHostPath(norm) || !ContainsConfinedVmMarker(norm)) return false;

    struct stat st {};
    if (lstat(norm.c_str(), &st) != 0) return false;
    if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) return false;

    char rp_buf[PATH_MAX] = {0};
    if (realpath(norm.c_str(), rp_buf) != nullptr) {
        const std::string canon = NormalizeSlashes(std::string(rp_buf));
        if (IsForbiddenHostPath(canon) || !ContainsConfinedVmMarker(canon)) return false;
    }
    return true;
}

bool IsValidNativeLibDir(const std::string& native_lib_dir) {
    if (native_lib_dir.empty() || native_lib_dir.front() != '/') return false;
    if (ContainsShellMeta(native_lib_dir) || HasDotDotSegment(native_lib_dir)) return false;
    struct stat st {};
    if (lstat(native_lib_dir.c_str(), &st) != 0) return false;
    return !S_ISLNK(st.st_mode) && S_ISDIR(st.st_mode);
}

bool IsValidConfinedLogsDir(const std::string& logs_dir, const std::string& rootfs_path) {
    if (logs_dir.empty() || logs_dir.front() != '/') return false;
    if (ContainsShellMeta(logs_dir) || HasDotDotSegment(logs_dir)) return false;
    const std::string norm = NormalizeSlashes(logs_dir);
    if (IsForbiddenHostPath(norm)) return false;
    const std::string norm_root = NormalizeSlashes(rootfs_path);
    const bool in_hypervm = (norm.find("/HyperVM/") != std::string::npos ||
                             (norm.size() >= 8 && norm.compare(norm.size() - 8, 8, "/HyperVM") == 0));
    const bool in_rootfs = (!norm_root.empty() && norm.size() > norm_root.size() &&
                            norm.compare(0, norm_root.size(), norm_root) == 0 &&
                            norm[norm_root.size()] == '/');
    if (!in_hypervm && !in_rootfs) return false;
    struct stat st {};
    if (lstat(norm.c_str(), &st) == 0) {
        if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) return false;
    }
    return true;
}

bool IsAllowedStagedHostFile(const std::string& host_file, const std::string& rootfs_path) {
    if (host_file.empty() || host_file.front() != '/') return false;
    if (ContainsShellMeta(host_file) || HasDotDotSegment(host_file)) return false;
    const std::string norm = NormalizeSlashes(host_file);
    if (IsForbiddenHostPath(norm)) return false;

    struct stat st {};
    if (lstat(norm.c_str(), &st) != 0) return false;
    if (S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) return false;

    char rp_buf[PATH_MAX] = {0};
    std::string canon = norm;
    if (realpath(norm.c_str(), rp_buf) != nullptr) {
        canon = NormalizeSlashes(std::string(rp_buf));
        if (IsForbiddenHostPath(canon)) return false;
    }
    const std::string norm_root = NormalizeSlashes(rootfs_path);
    return (canon.find("/HyperVM/") != std::string::npos ||
            canon.find("/cache/") != std::string::npos ||
            canon.find("/files/") != std::string::npos ||
            (!norm_root.empty() && canon.rfind(norm_root + "/", 0) == 0));
}

bool IsValidScreenshotPath(const std::string& out_ppm_path) {
    if (out_ppm_path.empty() || out_ppm_path.front() != '/') return false;
    if (ContainsShellMeta(out_ppm_path) || HasDotDotSegment(out_ppm_path)) return false;
    const std::string norm = NormalizeSlashes(out_ppm_path);
    if (IsForbiddenHostPath(norm)) return false;
    const bool allowed = (norm.find("/HyperVM/") != std::string::npos ||
                          norm.find("/files/") != std::string::npos ||
                          norm.find("/cache/") != std::string::npos);
    if (!allowed) return false;
    struct stat st {};
    if (lstat(norm.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) return false;
    return true;
}

bool EnsureDirRecursiveNoSymlink(const std::string& path, mode_t mode) {
    if (path.empty() || path.front() != '/' || HasDotDotSegment(path)) return false;
    const std::string norm = NormalizeSlashes(path);
    std::string cur;
    std::stringstream ss(norm);
    std::string seg;
    while (std::getline(ss, seg, '/')) {
        if (seg.empty()) continue;
        cur += "/" + seg;
        struct stat st {};
        if (lstat(cur.c_str(), &st) == 0) {
            if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
                errno = ELOOP;
                return false;
            }
        } else {
            if (mkdir(cur.c_str(), mode) != 0 && errno != EEXIST) {
                return false;
            }
            if (lstat(cur.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
                errno = ELOOP;
                return false;
            }
        }
    }
    chmod(norm.c_str(), mode);
    return true;
}

bool SplitCleanRelSegments(const std::string& rel, std::vector<std::string>* out) {
    if (!out || rel.empty() || rel.find('\0') != std::string::npos) return false;
    out->clear();
    std::stringstream ss(rel);
    std::string seg;
    while (std::getline(ss, seg, '/')) {
        if (seg.empty() || seg == ".") continue;
        if (seg == "..") return false;
        out->push_back(seg);
    }
    return !out->empty();
}

bool ResolveParentInsideRootfsNoFollow(
    const std::string& rootfs_path,
    const std::string& rel_path,
    bool create_missing,
    mode_t dir_mode,
    std::string* out_abs_path
) {
    if (!IsValidConfinedRootfs(rootfs_path) || !out_abs_path) {
        errno = EACCES;
        return false;
    }
    std::vector<std::string> segs;
    if (!SplitCleanRelSegments(rel_path, &segs)) {
        errno = EINVAL;
        return false;
    }
    std::string cur = NormalizeSlashes(rootfs_path);
    for (size_t i = 0; i + 1 < segs.size(); ++i) {
        cur += "/" + segs[i];
        struct stat st {};
        if (lstat(cur.c_str(), &st) == 0) {
            if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
                errno = ELOOP;
                return false;
            }
        } else if (create_missing) {
            if (mkdir(cur.c_str(), dir_mode) != 0 && errno != EEXIST) {
                return false;
            }
            if (lstat(cur.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
                errno = ELOOP;
                return false;
            }
        } else {
            errno = ENOENT;
            return false;
        }
    }
    *out_abs_path = cur + "/" + segs.back();
    return true;
}

bool EnsureDirInsideRootfsNoFollow(const std::string& rootfs_path, const std::string& rel_dir, mode_t mode) {
    std::string full_dir;
    if (!ResolveParentInsideRootfsNoFollow(rootfs_path, rel_dir, true, mode, &full_dir)) {
        return false;
    }
    struct stat st {};
    if (lstat(full_dir.c_str(), &st) == 0) {
        if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
            errno = ELOOP;
            return false;
        }
    } else {
        if (mkdir(full_dir.c_str(), mode) != 0 && errno != EEXIST) {
            return false;
        }
        if (lstat(full_dir.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
            errno = ELOOP;
            return false;
        }
    }
    chmod(full_dir.c_str(), mode);
    return true;
}

bool FileExistsRegularNoFollow(const std::string& rootfs_path, const std::string& rel_path) {
    std::string target;
    if (!ResolveParentInsideRootfsNoFollow(rootfs_path, rel_path, false, 0755, &target)) {
        return false;
    }
    struct stat st {};
    return lstat(target.c_str(), &st) == 0 && !S_ISLNK(st.st_mode) && S_ISREG(st.st_mode);
}

bool ReadFileInsideRootfsNoFollow(const std::string& rootfs_path, const std::string& rel_path, std::string* out) {
    if (!out) return false;
    std::string target;
    if (!ResolveParentInsideRootfsNoFollow(rootfs_path, rel_path, false, 0755, &target)) {
        return false;
    }
    int fd = open(target.c_str(), O_RDONLY | O_NOFOLLOW);
    if (fd < 0) return false;
    struct stat st {};
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > 16 * 1024 * 1024) {
        close(fd);
        return false;
    }
    out->clear();
    char buf[8192];
    ssize_t n;
    while ((n = read(fd, buf, sizeof(buf))) > 0) {
        out->append(buf, static_cast<size_t>(n));
    }
    close(fd);
    return (n == 0);
}

bool WriteFileInsideRootfsNoFollow(
    const std::string& rootfs_path,
    const std::string& rel_path,
    const std::string& content,
    mode_t mode,
    bool replace_leaf_symlink = false,
    int* out_errno = nullptr
) {
    std::string target;
    if (!ResolveParentInsideRootfsNoFollow(rootfs_path, rel_path, true, 0755, &target)) {
        if (out_errno) *out_errno = errno;
        return false;
    }
    struct stat st {};
    if (lstat(target.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) {
        if (!replace_leaf_symlink) {
            if (out_errno) *out_errno = ELOOP;
            return false;
        }
        if (unlink(target.c_str()) != 0) {
            if (out_errno) *out_errno = errno;
            return false;
        }
    }
    int fd = open(target.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, mode);
    if (fd < 0) {
        if (out_errno) *out_errno = errno;
        return false;
    }
    size_t off = 0;
    while (off < content.size()) {
        ssize_t w = write(fd, content.data() + off, content.size() - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            if (out_errno) *out_errno = errno;
            close(fd);
            return false;
        }
        off += static_cast<size_t>(w);
    }
    fchmod(fd, mode);
    close(fd);
    return true;
}

bool CopyFileInsideRootfsNoFollow(
    const std::string& src_abs,
    const std::string& rootfs_path,
    const std::string& rel_dst,
    mode_t mode,
    bool replace_leaf_symlink = true,
    int* out_errno = nullptr
) {
    if (src_abs.empty() || HasDotDotSegment(src_abs)) {
        if (out_errno) *out_errno = EINVAL;
        return false;
    }
    struct stat src_st {};
    if (lstat(src_abs.c_str(), &src_st) != 0 || S_ISLNK(src_st.st_mode) || !S_ISREG(src_st.st_mode)) {
        if (out_errno) *out_errno = (errno != 0) ? errno : EACCES;
        return false;
    }
    int in_fd = open(src_abs.c_str(), O_RDONLY | O_NOFOLLOW);
    if (in_fd < 0) {
        if (out_errno) *out_errno = errno;
        return false;
    }

    std::string dst;
    if (!ResolveParentInsideRootfsNoFollow(rootfs_path, rel_dst, true, 0755, &dst)) {
        if (out_errno) *out_errno = errno;
        close(in_fd);
        return false;
    }
    struct stat dst_st {};
    if (lstat(dst.c_str(), &dst_st) == 0 && S_ISLNK(dst_st.st_mode)) {
        if (!replace_leaf_symlink) {
            if (out_errno) *out_errno = ELOOP;
            close(in_fd);
            return false;
        }
        unlink(dst.c_str());
    }

    int out_fd = open(dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, mode);
    if (out_fd < 0) {
        if (out_errno) *out_errno = errno;
        close(in_fd);
        return false;
    }

    char buf[65536];
    ssize_t n;
    while ((n = read(in_fd, buf, sizeof(buf))) > 0) {
        size_t off = 0;
        while (off < static_cast<size_t>(n)) {
            ssize_t w = write(out_fd, buf + off, static_cast<size_t>(n) - off);
            if (w < 0) {
                if (errno == EINTR) continue;
                if (out_errno) *out_errno = errno;
                close(in_fd);
                close(out_fd);
                return false;
            }
            off += static_cast<size_t>(w);
        }
    }
    if (n < 0) {
        if (out_errno) *out_errno = errno;
        close(in_fd);
        close(out_fd);
        return false;
    }
    fchmod(out_fd, mode);
    close(in_fd);
    close(out_fd);
    return true;
}

void CloseInheritedFdsAbove(int max_keep_fd) {
    long max_fd_l = sysconf(_SC_OPEN_MAX);
    int max_fd = (max_fd_l > max_keep_fd && max_fd_l <= 4096) ? static_cast<int>(max_fd_l) : 4096;
    for (int fd = max_keep_fd + 1; fd < max_fd; ++fd) {
        close(fd);
    }
}

void EnsureHalInVintfManifest(
    std::string* xml,
    bool* changed,
    const char* pkg,
    const char* transport,
    const char* ver,
    const char* iface
) {
    if (!xml || !changed) return;
    const std::string needle = std::string("<name>") + pkg + "</name>";
    if (xml->find(needle) != std::string::npos) return;

    const size_t end_pos = xml->rfind("</manifest>");
    if (end_pos == std::string::npos) return;

    std::ostringstream blk;
    blk << "    <hal format=\"hidl\">\n"
        << "        <name>" << pkg << "</name>\n"
        << "        <transport" << (std::strcmp(transport, "passthrough") == 0 ? " arch=\"64\"" : "")
        << ">" << transport << "</transport>\n"
        << "        <version>" << ver << "</version>\n"
        << "        <interface>\n"
        << "            <name>" << iface << "</name>\n"
        << "            <instance>default</instance>\n"
        << "        </interface>\n"
        << "    </hal>\n";
    xml->insert(end_pos, blk.str());
    *changed = true;
}

} // namespace

VmEngine::VmEngine() = default;

VmEngine::~VmEngine() {
    StopVm();
}

static std::string FindSuBinary() {
    const char* su_paths[] = {
        "/system/bin/su",
        "/system/xbin/su",
        "/sbin/su",
        "/sbin/.magisk/bin/su",
        "/debug_ramdisk/su",
        "/debug_ramdisk/.magisk/bin/su",
        "/data/adb/ksu/bin/su",
        "/data/adb/ap/bin/su",
        "/vendor/bin/su",
        "/su/bin/su",
    };
    for (const char* p : su_paths) {
        if (access(p, X_OK) == 0) {
            return std::string(p);
        }
    }
    return "";
}

bool VmEngine::CheckHostRoot() const {
    if (!FindSuBinary().empty()) return true;
    return access("/data/adb/magisk/magisk64", X_OK) == 0;
}

bool VmEngine::ExecuteRootCommand(const std::string& shell_cmd) const {
    const std::string su_bin = FindSuBinary();
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        CloseInheritedFdsAbove(2);
        if (!su_bin.empty()) {
            execl(su_bin.c_str(), "su", "-c", shell_cmd.c_str(), nullptr);
        } else if (access("/data/adb/magisk/magisk64", X_OK) == 0) {
            execl("/data/adb/magisk/magisk64", "magisk64", "su", "-c", shell_cmd.c_str(), nullptr);
        }
        execlp("su", "su", "-c", shell_cmd.c_str(), nullptr);
        _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

void VmEngine::RotateAndPrepareLogFile(
    const std::string& vm_id,
    const std::string& rootfs_path,
    const std::string& logs_dir
) {
    std::lock_guard<std::mutex> lock(log_mutex_);
    if (!IsValidVmId(vm_id) || !IsValidConfinedRootfs(rootfs_path)) {
        active_log_path_.clear();
        return;
    }

    std::string chosen_dir;
    if (IsValidConfinedLogsDir(logs_dir, rootfs_path) && EnsureDirRecursiveNoSymlink(logs_dir, 0775)) {
        chosen_dir = NormalizeSlashes(logs_dir);
    } else if (EnsureDirInsideRootfsNoFollow(rootfs_path, "tmp/logs", 0775)) {
        chosen_dir = NormalizeSlashes(rootfs_path) + "/tmp/logs";
    } else {
        active_log_path_.clear();
        return;
    }

    const std::string probe_path = chosen_dir + "/.probe";
    int probe_fd = open(probe_path.c_str(), O_CREAT | O_WRONLY | O_TRUNC | O_NOFOLLOW, 0666);
    if (probe_fd >= 0) {
        close(probe_fd);
        unlink(probe_path.c_str());
    } else if (EnsureDirInsideRootfsNoFollow(rootfs_path, "tmp/logs", 0775)) {
        chosen_dir = NormalizeSlashes(rootfs_path) + "/tmp/logs";
    } else {
        active_log_path_.clear();
        return;
    }

    // Keep the 3 most recent logs: latest, _1, _2
    const std::string latest = chosen_dir + "/boot_" + vm_id + "_latest.log";
    const std::string rot1 = chosen_dir + "/boot_" + vm_id + "_1.log";
    const std::string rot2 = chosen_dir + "/boot_" + vm_id + "_2.log";

    struct stat lst {};
    if (lstat(rot2.c_str(), &lst) == 0 && S_ISLNK(lst.st_mode)) unlink(rot2.c_str());
    if (lstat(rot1.c_str(), &lst) == 0 && S_ISLNK(lst.st_mode)) unlink(rot1.c_str());
    if (lstat(latest.c_str(), &lst) == 0 && S_ISLNK(lst.st_mode)) unlink(latest.c_str());

    unlink(rot2.c_str());
    if (access(rot1.c_str(), F_OK) == 0) {
        rename(rot1.c_str(), rot2.c_str());
    }
    if (access(latest.c_str(), F_OK) == 0) {
        rename(latest.c_str(), rot1.c_str());
    }

    active_log_path_ = latest;
    int fd = open(active_log_path_.c_str(), O_CREAT | O_WRONLY | O_TRUNC | O_NOFOLLOW, 0666);
    if (fd >= 0) {
        fchmod(fd, 0666);
        close(fd);
    } else {
        active_log_path_.clear();
    }
}

void VmEngine::LogDiagnostic(const char* level, const char* fmt, ...) const {
    char msg[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    const int prio = (std::strcmp(level, "ERROR") == 0) ? ANDROID_LOG_ERROR
                   : (std::strcmp(level, "WARN") == 0)  ? ANDROID_LOG_WARN
                                                        : ANDROID_LOG_INFO;
    __android_log_print(prio, LOG_TAG, "[%s] %s", level, msg);

    std::lock_guard<std::mutex> lock(log_mutex_);
    if (active_log_path_.empty()) return;

    FILE* fp = std::fopen(active_log_path_.c_str(), "a");
    if (fp != nullptr) {
        std::fprintf(fp, "[%s] [%s] %s\n", FormatTimestamp().c_str(), level, msg);
        std::fflush(fp);
        std::fclose(fp);
    }
}

std::string VmEngine::GetLatestLogPath() const {
    std::lock_guard<std::mutex> lock(log_mutex_);
    return active_log_path_;
}

std::string VmEngine::ReadLatestLogTail(size_t max_bytes) const {
    std::string path;
    {
        std::lock_guard<std::mutex> lock(log_mutex_);
        path = active_log_path_;
    }
    if (path.empty()) return "";

    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        return "";
    }
    const std::streamoff total = in.tellg();
    if (total <= 0) return "";

    const size_t to_read = (static_cast<size_t>(total) > max_bytes)
                         ? max_bytes
                         : static_cast<size_t>(total);
    in.seekg(total - static_cast<std::streamoff>(to_read), std::ios::beg);
    std::string buf(to_read, '\0');
    in.read(&buf[0], static_cast<std::streamsize>(to_read));
    return buf;
}

bool VmEngine::DeployVirtualHals(const VmLaunchConfig& config) {
    if (!IsValidConfinedRootfs(config.rootfs_path) || !IsValidNativeLibDir(config.native_lib_dir)) {
        LogDiagnostic("ERROR", "DeployVirtualHals refused invalid rootfs or native_lib_dir");
        return false;
    }

    const std::string& r = config.rootfs_path;
    const std::string hwc_src = config.native_lib_dir + "/hwcomposer.virtual.so";
    const std::string gralloc_src = config.native_lib_dir + "/gralloc.virtual.so";
    const std::string egl_src = config.native_lib_dir + "/libGLES_hypervm.so";

    const char* hw_dirs[] = {"vendor/lib64/hw", "system/vendor/lib64/hw", "system/lib64/hw"};
    for (const char* rel_dir : hw_dirs) {
        if (!EnsureDirInsideRootfsNoFollow(r, rel_dir, 0755)) {
            const int mkdir_err = errno;
            if (std::strcmp(rel_dir, "system/vendor/lib64/hw") != 0 && mkdir_err != ELOOP) {
                LogDiagnostic("ERROR", "Failed creating HAL directory %s/%s (errno=%d: %s)",
                              r.c_str(), rel_dir, mkdir_err, std::strerror(mkdir_err));
            }
            continue;
        }
        int err = 0;
        const std::string d(rel_dir);
        if (!CopyFileInsideRootfsNoFollow(hwc_src, r, d + "/hwcomposer.virtual.so", 0644, true, &err)) {
            LogDiagnostic("ERROR", "Failed copying hwcomposer.virtual.so -> %s (errno=%d: %s)",
                          rel_dir, err, std::strerror(err));
        } else {
            CopyFileInsideRootfsNoFollow(hwc_src, r, d + "/hwcomposer.default.so", 0644, true, nullptr);
        }
        if (!CopyFileInsideRootfsNoFollow(gralloc_src, r, d + "/gralloc.virtual.so", 0644, true, &err)) {
            LogDiagnostic("ERROR", "Failed copying gralloc.virtual.so -> %s (errno=%d: %s)",
                          rel_dir, err, std::strerror(err));
        } else {
            CopyFileInsideRootfsNoFollow(gralloc_src, r, d + "/gralloc.default.so", 0644, true, nullptr);
        }
    }
    LogDiagnostic("INFO", "Deployed virtual HWC & Gralloc HALs from %s", config.native_lib_dir.c_str());

    // Deploy monolithic virtual software EGL/GLES driver only (avoid duplicate TLS/globals across split names)
    if (access(egl_src.c_str(), R_OK) == 0) {
        const char* egl_dirs[] = {"vendor/lib64/egl", "system/vendor/lib64/egl", "system/lib64/egl"};
        const char* stale_split_names[] = {
            "libEGL_hypervm.so",
            "libGLESv1_CM_hypervm.so",
            "libGLESv2_hypervm.so",
        };
        for (const char* rel_dir : egl_dirs) {
            if (!EnsureDirInsideRootfsNoFollow(r, rel_dir, 0755)) continue;
            CopyFileInsideRootfsNoFollow(egl_src, r, std::string(rel_dir) + "/libGLES_hypervm.so", 0644, true, nullptr);
            for (const char* stale : stale_split_names) {
                std::string stale_abs;
                if (ResolveParentInsideRootfsNoFollow(r, std::string(rel_dir) + "/" + stale, false, 0755, &stale_abs)) {
                    struct stat st_stale {};
                    if (lstat(stale_abs.c_str(), &st_stale) == 0 && (S_ISREG(st_stale.st_mode) || S_ISLNK(st_stale.st_mode))) {
                        unlink(stale_abs.c_str());
                    }
                }
            }
        }
        LogDiagnostic("INFO", "Deployed virtual EGL/GLES driver libGLES_hypervm.so");
    } else {
        LogDiagnostic("WARN", "libGLES_hypervm.so missing at %s", egl_src.c_str());
    }

    // Deploy guest LD_PRELOAD shim (props + SELinux permissive + binder IPC + logcat bridge)
    const std::string shims_src = config.native_lib_dir + "/libhypervm_shims.so";
    if (EnsureDirInsideRootfsNoFollow(r, "system/lib64", 0755)) {
        int err = 0;
        if (!CopyFileInsideRootfsNoFollow(shims_src, r, "system/lib64/libhypervm_shims.so", 0644, true, &err)) {
            LogDiagnostic("ERROR", "Failed copying libhypervm_shims.so (errno=%d: %s)",
                          err, std::strerror(err));
        } else {
            LogDiagnostic("INFO", "Deployed guest shim libhypervm_shims.so");
        }
    }

    const std::string binderd_src = config.native_lib_dir + "/libhypervm_binderd.so";
    if (EnsureDirInsideRootfsNoFollow(r, "system/bin", 0755)) {
        int err = 0;
        if (!CopyFileInsideRootfsNoFollow(binderd_src, r, "system/bin/hypervm_binderd", 0755, true, &err)) {
            LogDiagnostic("ERROR", "Failed copying libhypervm_binderd.so (errno=%d: %s)",
                          err, std::strerror(err));
        } else {
            LogDiagnostic("INFO", "Deployed userspace binder broker hypervm_binderd");
        }
    }

    // Deploy Passthrough Gralloc 2.0 Mapper HAL (android.hardware.graphics.mapper@2.0-impl.so)
    const std::string mapper_src = config.native_lib_dir + "/libhypervm_mapper.so";
    if (access(mapper_src.c_str(), R_OK) == 0) {
        const char* mapper_dirs[] = {"vendor/lib64/hw", "system/vendor/lib64/hw", "system/lib64/hw"};
        int copied = 0;
        for (const char* rel_dir : mapper_dirs) {
            if (!EnsureDirInsideRootfsNoFollow(r, rel_dir, 0755)) continue;
            if (CopyFileInsideRootfsNoFollow(mapper_src, r, std::string(rel_dir) + "/android.hardware.graphics.mapper@2.0-impl.so", 0644, true, nullptr)) {
                copied++;
            }
        }
        if (copied > 0) {
            LogDiagnostic("INFO", "Deployed virtual graphics.mapper@2.0 HAL");
        }
    }

    // Deploy Binderized Treble HIDL HAL services (ConfigStore 1.1, Allocator 2.0, Composer 2.1)
    const std::string treble_hal_src = config.native_lib_dir + "/libhypervm_treble_hal.so";
    if (access(treble_hal_src.c_str(), R_OK) == 0) {
        const char* hal_bin_dirs[] = {"vendor/bin/hw", "system/vendor/bin/hw"};
        const char* hal_names[] = {
            "android.hardware.configstore@1.1-service",
            "android.hardware.graphics.allocator@2.0-service",
            "android.hardware.graphics.composer@2.1-service",
        };
        int deployed_hals = 0;
        for (const char* rel_dir : hal_bin_dirs) {
            if (!EnsureDirInsideRootfsNoFollow(r, rel_dir, 0755)) continue;
            for (const char* hname : hal_names) {
                if (CopyFileInsideRootfsNoFollow(treble_hal_src, r, std::string(rel_dir) + "/" + hname, 0755, true, nullptr)) {
                    deployed_hals++;
                }
            }
        }
        if (deployed_hals > 0) {
            LogDiagnostic("INFO", "Deployed Treble HIDL HAL services (configstore@1.1, allocator@2.0, composer@2.1)");
        }
    } else {
        LogDiagnostic("WARN", "libhypervm_treble_hal.so missing at %s", treble_hal_src.c_str());
    }
    return true;
}

static std::string DetectGuestEglTag(const std::string& rootfs) {
    if (FileExistsRegularNoFollow(rootfs, "vendor/lib64/egl/libGLES_hypervm.so") ||
        FileExistsRegularNoFollow(rootfs, "system/vendor/lib64/egl/libGLES_hypervm.so") ||
        FileExistsRegularNoFollow(rootfs, "system/lib64/egl/libGLES_hypervm.so") ||
        FileExistsRegularNoFollow(rootfs, "vendor/lib64/egl/libEGL_hypervm.so") ||
        FileExistsRegularNoFollow(rootfs, "system/vendor/lib64/egl/libEGL_hypervm.so") ||
        FileExistsRegularNoFollow(rootfs, "system/lib64/egl/libEGL_hypervm.so")) {
        return "hypervm";
    }
    if (FileExistsRegularNoFollow(rootfs, "system/lib64/egl/libEGL_swiftshader.so") ||
        FileExistsRegularNoFollow(rootfs, "vendor/lib64/egl/libEGL_swiftshader.so")) {
        return "swiftshader";
    }
    if (!FileExistsRegularNoFollow(rootfs, "system/lib64/egl/libGLES_android.so")) {
        return "hypervm";
    }
    return "android";
}

static void SanitizeUnsafeSymlinksInSubdir(const std::string& rootfs, const std::string& rel_dir) {
    std::string dir_abs = NormalizeSlashes(rootfs);
    std::string guest_parent = "/";
    if (!rel_dir.empty() && rel_dir != ".") {
        if (!ResolveParentInsideRootfsNoFollow(rootfs, rel_dir + "/.probe", false, 0755, &dir_abs)) {
            return;
        }
        const size_t slash = dir_abs.find_last_of('/');
        if (slash != std::string::npos) dir_abs = dir_abs.substr(0, slash);
        guest_parent = "/" + rel_dir;
    }

    DIR* dp = opendir(dir_abs.c_str());
    if (!dp) return;
    struct dirent* ent = nullptr;
    while ((ent = readdir(dp)) != nullptr) {
        if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
        const std::string child = dir_abs + "/" + ent->d_name;
        struct stat st {};
        if (lstat(child.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) {
            char target[PATH_MAX] = {0};
            ssize_t n = readlink(child.c_str(), target, sizeof(target) - 1);
            if (n <= 0) {
                unlink(child.c_str());
                continue;
            }
            target[n] = '\0';
            if (guest_parent == "/" && std::strcmp(ent->d_name, "sdcard") == 0 &&
                std::strcmp(target, "storage/emulated/0") == 0) {
                continue;
            }
            if (!hypervm_is_safe_guest_symlink(target, guest_parent.c_str())) {
                unlink(child.c_str());
            }
        }
    }
    closedir(dp);
}

static int PatchGuestEglAndProps(const std::string& rootfs, const std::string& egl_tag) {
    if (!IsValidConfinedRootfs(rootfs)) return 0;

    // 1. Ensure matching egl.cfg exists across system/vendor lib/lib64
    if (egl_tag != "adreno") {
        const char* egl_cfgs[] = {
            "system/lib64/egl/egl.cfg",
            "system/lib/egl/egl.cfg",
            "vendor/lib64/egl/egl.cfg",
            "vendor/lib/egl/egl.cfg",
            "system/vendor/lib64/egl/egl.cfg",
            "system/vendor/lib/egl/egl.cfg",
        };
        const std::string cfg_content = std::string("0 0 ") + egl_tag + "\n";
        for (const char* rel_cfg : egl_cfgs) {
            WriteFileInsideRootfsNoFollow(rootfs, rel_cfg, cfg_content, 0644, true, nullptr);
        }
    }

    // 2. Self-heal guest build.prop EGL & HW composition flags safely (never following symlinks)
    const char* prop_files[] = {
        "system/build.prop",
        "system/etc/prop.default",
        "vendor/build.prop",
        "vendor/default.prop",
        "system/vendor/build.prop",
        "system/vendor/default.prop",
        "product/build.prop",
        "product/etc/build.prop",
        "default.prop",
        "prop.default",
    };
    int healed = 0;
    const std::string target_egl_line = "ro.hardware.egl=" + egl_tag;
    for (const char* rel_prop : prop_files) {
        std::string raw;
        if (!ReadFileInsideRootfsNoFollow(rootfs, rel_prop, &raw)) continue;
        std::istringstream in(raw);
        std::string line;
        std::ostringstream rewritten;
        bool changed = false;
        bool saw_egl = false;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("ro.hardware.egl=", 0) == 0) {
                saw_egl = true;
                if (line != target_egl_line) {
                    rewritten << target_egl_line << "\n";
                    changed = true;
                } else {
                    rewritten << line << "\n";
                }
            } else if (line == "debug.sf.hw=1") {
                rewritten << "debug.sf.hw=0\n";
                changed = true;
            } else if (line == "debug.egl.hw=1") {
                rewritten << "debug.egl.hw=0\n";
                changed = true;
            } else {
                rewritten << line << "\n";
            }
        }
        if (!saw_egl && std::strcmp(rel_prop, "system/build.prop") == 0) {
            rewritten << target_egl_line << "\n";
            changed = true;
        }
        if (changed) {
            if (WriteFileInsideRootfsNoFollow(rootfs, rel_prop, rewritten.str(), 0644, false, nullptr)) {
                healed++;
            }
        }
    }

    // 3. Relax isolated linker namespaces in ld.config*.txt so LD_PRELOAD and virtual HALs load
    const char* ld_files[] = {
        "linkerconfig/ld.config.txt",
        "system/etc/ld.config.txt",
        "system/etc/ld.config.27.txt",
        "system/etc/ld.config.28.txt",
        "system/etc/ld.config.29.txt",
        "system/etc/ld.config.30.txt",
        "system/etc/ld.config.31.txt",
        "system/etc/ld.config.32.txt",
        "system/etc/ld.config.33.txt",
        "system/etc/ld.config.vndk_lite.txt",
        "vendor/etc/ld.config.txt",
    };
    for (const char* rel_ld : ld_files) {
        std::string raw;
        if (!ReadFileInsideRootfsNoFollow(rootfs, rel_ld, &raw)) continue;
        std::istringstream in(raw);
        std::string line;
        std::ostringstream rewritten;
        bool changed = false;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.find(".isolated = true") != std::string::npos ||
                line.find(".isolated=true") != std::string::npos) {
                const size_t pos = line.find("true");
                if (pos != std::string::npos) {
                    line.replace(pos, 4, "false");
                    changed = true;
                }
            }
            rewritten << line << "\n";
        }
        if (changed) {
            WriteFileInsideRootfsNoFollow(rootfs, rel_ld, rewritten.str(), 0644, false, nullptr);
        }
    }

    return healed;
}

bool VmEngine::PrepareGuestEnvironment(const VmLaunchConfig& config) {
    if (!IsValidVmId(config.vm_id) || !IsValidConfinedRootfs(config.rootfs_path)) {
        LogDiagnostic("ERROR", "PrepareGuestEnvironment refused invalid/unconfined VM rootfs");
        return false;
    }

    const std::string r = NormalizeSlashes(config.rootfs_path);
    const std::pair<const char*, mode_t> dirs[] = {
        {"dev/hypervm", 0777},
        {"dev/input", 0755},
        {"dev/socket", 0777},
        {"dev/pts", 0755},
        {"proc", 0555},
        {"sys", 0555},
        {"data/hypervm", 0777},
        {"data/hypervm/apk_queue", 0777},
        {"data/local/tmp", 0771},
        {"data/dalvik-cache", 0771},
        {"data/dalvik-cache/arm64", 0771},
        {"data/dalvik-cache/arm", 0771},
        {"data/system", 0775},
        {"data/system/users/0", 0700},
        {"data/misc", 01771},
        {"data/misc/wifi", 0770},
        {"data/misc/profiles/cur/0", 0771},
        {"data/misc/profiles/ref", 0771},
        {"data/misc/apexdata", 0711},
        {"data/property", 0700},
        {"data/anr", 0775},
        {"data/tombstones", 0775},
        {"data/app", 0771},
        {"data/data", 0771},
        {"data/user/0", 0700},
        {"data/user_de/0", 0700},
        {"cache", 0770},
        {"mnt/runtime/default/emulated/0", 0775},
        {"storage/emulated/0/Download", 0775},
        {"tmp", 0777},
    };
    for (const auto& entry : dirs) {
        EnsureDirInsideRootfsNoFollow(r, entry.first, entry.second);
    }

    // Clear stale runtime IPC state strictly inside container rootfs
    const char* stale_ipc[] = {
        "data/hypervm/props.shm",
        "dev/socket/hypervm_binder",
        "dev/socket/hypervm_hwbinder",
        "dev/socket/hypervm_vndbinder",
        "dev/socket/zygote",
        "dev/socket/netd",
        "dev/socket/dnsproxyd",
        "dev/socket/fwmarkd",
        "dev/socket/mdns",
    };
    for (const char* rel_ipc : stale_ipc) {
        std::string abs_ipc;
        if (ResolveParentInsideRootfsNoFollow(r, rel_ipc, false, 0755, &abs_ipc)) {
            unlink(abs_ipc.c_str());
        }
    }

    // Scrub any host-escaping symlinks inside key container paths before launch
    const char* sanitize_dirs[] = {
        ".", "tmp", "data", "data/hypervm", "data/hypervm/apk_queue",
        "data/local", "data/local/tmp", "etc", "system/bin", "system/lib64/egl", "vendor/lib64/egl"
    };
    for (const char* sdir : sanitize_dirs) {
        SanitizeUnsafeSymlinksInSubdir(r, sdir);
    }

    // Force /sdcard inside guest rootfs to point relatively to storage/emulated/0 (never host!)
    std::string sdcard_link;
    if (ResolveParentInsideRootfsNoFollow(r, "sdcard", false, 0755, &sdcard_link)) {
        struct stat sd_st {};
        if (lstat(sdcard_link.c_str(), &sd_st) == 0) {
            if (S_ISLNK(sd_st.st_mode)) {
                char link_buf[PATH_MAX] = {0};
                const ssize_t n = readlink(sdcard_link.c_str(), link_buf, sizeof(link_buf) - 1);
                const std::string target = (n > 0) ? std::string(link_buf, static_cast<size_t>(n)) : "";
                if (target != "storage/emulated/0") {
                    unlink(sdcard_link.c_str());
                }
            }
        }
        if (lstat(sdcard_link.c_str(), &sd_st) != 0) {
            symlink("storage/emulated/0", sdcard_link.c_str());
        }
    }

    if (!FileExistsRegularNoFollow(r, "system/build.prop")) {
        LogDiagnostic("WARN", "Guest rootfs appears incomplete (missing system/build.prop)");
    }

    // Deploy virtual HALs + virtual EGL driver first so DetectGuestEglTag sees libGLES_hypervm.so
    DeployVirtualHals(config);
    const std::string egl_tag = DetectGuestEglTag(r);
    const int healed_props = PatchGuestEglAndProps(r, egl_tag);
    LogDiagnostic("INFO", "Selected guest EGL driver: %s (healed %d prop files)", egl_tag.c_str(), healed_props);

    // Write runtime hypervm guest settings prop override
    const std::string safe_model = SanitizePropValue(config.spoof_model);
    std::ostringstream prop_ss;
    prop_ss << "persist.hypervm.root=" << (config.root_enabled ? "1" : "0") << "\n";
    prop_ss << "ro.product.model=" << safe_model << "\n";
    prop_ss << "ro.product.cpu.abi=arm64-v8a\n";
    prop_ss << "ro.product.cpu.abilist=arm64-v8a,armeabi-v7a,armeabi\n";
    prop_ss << "ro.product.cpu.abilist64=arm64-v8a\n";
    prop_ss << "ro.product.cpu.abilist32=armeabi-v7a,armeabi\n";
    prop_ss << "ro.zygote=zygote64\n";
    prop_ss << "ro.dalvik.vm.isa.arm64=arm64\n";
    prop_ss << "ro.dalvik.vm.isa.arm=arm\n";
    prop_ss << "ro.product.first_api_level=28\n";
    prop_ss << "ro.board.api_level=28\n";
    prop_ss << "ro.hardware=virtual\n";
    prop_ss << "ro.hardware.gralloc=virtual\n";
    prop_ss << "ro.hardware.hwcomposer=virtual\n";
    prop_ss << "ro.hardware.egl=" << egl_tag << "\n";
    prop_ss << "ro.hardware.vulkan=none\n";
    prop_ss << "ro.libagl=1\n";
    prop_ss << "debug.egl.hw=0\n";
    prop_ss << "debug.sf.hw=0\n";
    prop_ss << "debug.sf.no_hw_vsync=1\n";
    prop_ss << "debug.sf.latch_unsignaled=1\n";
    prop_ss << "debug.sf.disable_backpressure=1\n";
    prop_ss << "debug.renderengine.backend=gles\n";
    prop_ss << "debug.hwui.renderer=skiagl\n";
    prop_ss << "ro.opengles.version=131072\n";
    prop_ss << "dalvik.vm.extra-opts=-Xnorelocate\n";
    prop_ss << "ro.sf.lcd_density=" << (config.width >= 1440 ? "560" : "320") << "\n";
    prop_ss << "persist.hypervm.fps=" << config.fps << "\n";
    prop_ss << "persist.hypervm.ram_mb=" << config.ram_mb << "\n";
    prop_ss << "persist.hypervm.wifi=" << (config.share_wifi ? "1" : "0") << "\n";
    prop_ss << "wifi.interface=wlan0\n";
    prop_ss << "wlan.driver.status=" << (config.share_wifi ? "ok" : "unloaded") << "\n";
    prop_ss << "ro.radio.noril=yes\n";
    prop_ss << "persist.sys.wifi.country_code=VN\n";
    if (config.share_wifi) {
        prop_ss << "net.dns1=8.8.8.8\n";
        prop_ss << "net.dns2=1.1.1.1\n";
    }
    prop_ss << "persist.hypervm.cam=" << (config.share_camera ? "1" : "0") << "\n";
    prop_ss << "persist.hypervm.mic=" << (config.share_mic ? "1" : "0") << "\n";
    prop_ss << "persist.hypervm.gps=" << (config.share_gps ? "1" : "0") << "\n";
    prop_ss << "persist.hypervm.clipboard=" << (config.share_clipboard ? "1" : "0") << "\n";

    int prop_err = 0;
    if (!WriteFileInsideRootfsNoFollow(r, "data/local/hypervm_runtime.prop", prop_ss.str(), 0644, true, &prop_err)) {
        LogDiagnostic("WARN", "Cannot write data/local/hypervm_runtime.prop (errno=%d: %s)",
                      prop_err, std::strerror(prop_err));
    }

    {
        auto has_any_file = [&](const char* const* dirs, size_t n_dirs, const char* fname) -> bool {
            for (size_t i = 0; i < n_dirs; ++i) {
                if (FileExistsRegularNoFollow(r, std::string(dirs[i]) + "/" + fname)) return true;
            }
            return false;
        };
        const char* hw_bins[] = {"vendor/bin/hw", "system/vendor/bin/hw", "system/bin/hw"};
        const char* hw_libs[] = {"vendor/lib64/hw", "system/vendor/lib64/hw", "system/lib64/hw"};

        const char* cfg_ver = has_any_file(hw_bins, 3, "android.hardware.configstore@1.1-service")
                            ? "1.1"
                            : (has_any_file(hw_bins, 3, "android.hardware.configstore@1.0-service") ? "1.0" : nullptr);
        const char* alloc_ver = nullptr;
        const char* alloc_vers[] = {"2.0", "3.0", "4.0"};
        for (const char* v : alloc_vers) {
            const std::string bin = std::string("android.hardware.graphics.allocator@") + v + "-service";
            if (has_any_file(hw_bins, 3, bin.c_str())) {
                alloc_ver = v;
                break;
            }
        }
        const char* comp_ver = nullptr;
        const char* comp_vers[] = {"2.1", "2.2", "2.3", "2.4"};
        for (const char* v : comp_vers) {
            const std::string bin = std::string("android.hardware.graphics.composer@") + v + "-service";
            if (has_any_file(hw_bins, 3, bin.c_str())) {
                comp_ver = v;
                break;
            }
        }
        const char* map_ver = nullptr;
        const char* map_vers[] = {"2.0", "3.0", "4.0"};
        for (const char* v : map_vers) {
            const std::string impl = std::string("android.hardware.graphics.mapper@") + v + "-impl.so";
            if (has_any_file(hw_libs, 3, impl.c_str())) {
                map_ver = v;
                break;
            }
        }

        const char* vintf_candidates[] = {"vendor/manifest.xml", "vendor/etc/vintf/manifest.xml"};
        bool updated_any_existing = false;
        for (const char* rel_manifest : vintf_candidates) {
            std::string existing_xml;
            if (!ReadFileInsideRootfsNoFollow(r, rel_manifest, &existing_xml) || existing_xml.empty()) {
                continue;
            }
            updated_any_existing = true;
            bool changed = false;
            if (cfg_ver) {
                EnsureHalInVintfManifest(&existing_xml, &changed, "android.hardware.configstore", "hwbinder", cfg_ver, "ISurfaceFlingerConfigs");
            }
            if (alloc_ver) {
                EnsureHalInVintfManifest(&existing_xml, &changed, "android.hardware.graphics.allocator", "hwbinder", alloc_ver, "IAllocator");
            }
            if (comp_ver) {
                EnsureHalInVintfManifest(&existing_xml, &changed, "android.hardware.graphics.composer", "hwbinder", comp_ver, "IComposer");
            }
            if (map_ver) {
                EnsureHalInVintfManifest(&existing_xml, &changed, "android.hardware.graphics.mapper", "passthrough", map_ver, "IMapper");
            }
            if (changed) {
                WriteFileInsideRootfsNoFollow(r, rel_manifest, existing_xml, 0644, false, nullptr);
            }
        }

        if (!updated_any_existing) {
            std::string vxml = "<manifest version=\"1.0\" type=\"device\">\n</manifest>\n";
            bool changed = false;
            if (cfg_ver) {
                EnsureHalInVintfManifest(&vxml, &changed, "android.hardware.configstore", "hwbinder", cfg_ver, "ISurfaceFlingerConfigs");
            }
            if (alloc_ver) {
                EnsureHalInVintfManifest(&vxml, &changed, "android.hardware.graphics.allocator", "hwbinder", alloc_ver, "IAllocator");
            }
            if (comp_ver) {
                EnsureHalInVintfManifest(&vxml, &changed, "android.hardware.graphics.composer", "hwbinder", comp_ver, "IComposer");
            }
            if (map_ver) {
                EnsureHalInVintfManifest(&vxml, &changed, "android.hardware.graphics.mapper", "passthrough", map_ver, "IMapper");
            }
            WriteFileInsideRootfsNoFollow(r, "vendor/manifest.xml", vxml, 0644, false, nullptr);
        }
    }

    // Configure guest hosts & resolv.conf strictly inside verified rootfs directories (never dereference /etc symlink)
    const std::string hosts_body = "127.0.0.1 localhost\n::1 ip6-localhost\n";
    const std::string resolv_body = config.share_wifi
        ? "nameserver 8.8.8.8\nnameserver 1.1.1.1\n"
        : "# HyperVM guest Wi-Fi disabled\n";
    WriteFileInsideRootfsNoFollow(r, "system/etc/hosts", hosts_body, 0644, false, nullptr);
    WriteFileInsideRootfsNoFollow(r, "system/etc/resolv.conf", resolv_body, 0644, false, nullptr);
    struct stat etc_st {};
    if (lstat((r + "/etc").c_str(), &etc_st) == 0 && !S_ISLNK(etc_st.st_mode) && S_ISDIR(etc_st.st_mode)) {
        WriteFileInsideRootfsNoFollow(r, "etc/hosts", hosts_body, 0644, false, nullptr);
        WriteFileInsideRootfsNoFollow(r, "etc/resolv.conf", resolv_body, 0644, false, nullptr);
    }

    // Initialize shared framebuffer in /data/hypervm/fb0.shm and relative symlink /dev/hypervm/fb0.shm
    std::string shm_file;
    std::string shm_dev_link;
    if (!ResolveParentInsideRootfsNoFollow(r, "data/hypervm/fb0.shm", true, 0777, &shm_file) ||
        !ResolveParentInsideRootfsNoFollow(r, "dev/hypervm/fb0.shm", true, 0777, &shm_dev_link)) {
        LogDiagnostic("ERROR", "Refused unsafe shm path inside rootfs");
        return false;
    }
    errno = 0;
    if (!graphics_.InitializeShm(shm_file, config.width, config.height)) {
        const int err = errno;
        LogDiagnostic("ERROR", "GraphicsBridge::InitializeShm failed at %s (%ux%u, errno=%d: %s)",
                      shm_file.c_str(), config.width, config.height, err, std::strerror(err));
        return false;
    }
    unlink(shm_dev_link.c_str());
    symlink("../../data/hypervm/fb0.shm", shm_dev_link.c_str());
    graphics_.SetTargetFps(config.fps);
    LogDiagnostic("INFO", "GraphicsBridge initialized (%ux%u @ %u FPS, shm=%s)",
                  config.width, config.height, config.fps, shm_file.c_str());

    std::string input_node;
    if (!ResolveParentInsideRootfsNoFollow(r, "dev/input/event0", true, 0755, &input_node)) {
        LogDiagnostic("WARN", "InputBridge refused unsafe node path");
    } else {
        errno = 0;
        if (!input_.Initialize(input_node, config.width, config.height)) {
            const int err = errno;
            LogDiagnostic("WARN", "InputBridge::Initialize partial/failed at %s (errno=%d: %s)",
                          input_node.c_str(), err, std::strerror(err));
        } else {
            LogDiagnostic("INFO", "InputBridge ready at %s", input_node.c_str());
        }
    }

    return true;
}

std::string VmEngine::BuildContainerBootScript(const VmLaunchConfig& config, bool use_root) {
    if (!IsValidConfinedRootfs(config.rootfs_path) || !IsValidNativeLibDir(config.native_lib_dir)) {
        return "";
    }
    const std::string r = NormalizeSlashes(config.rootfs_path);
    const std::string egl_tag = DetectGuestEglTag(r);

    // Build CPU affinity hex mask for 2, 4, or 8 cores
    std::string cpu_mask = "ff";
    if (config.cpu_cores <= 2) cpu_mask = "03";
    else if (config.cpu_cores <= 4) cpu_mask = "0f";

    std::ostringstream ss;
    ss << "#!/system/bin/sh\n";
    ss << "ROOTFS=\"" << r << "\"\n";
    ss << "LOG_FILE=\"" << active_log_path_ << "\"\n";
    ss << "case \"$ROOTFS\" in\n";
    ss << "  \"\"|/|/sdcard*|/storage*|/mnt*|/system*|/vendor*|/product*|/data/media*|/data/local/tmp*|*..*)\n";
    ss << "    echo \"[BOOT] FATAL: Refusing unconfined ROOTFS='$ROOTFS'\" >&2\n";
    ss << "    exit 78\n";
    ss << "    ;;\n";
    ss << "esac\n";
    ss << "if [ ! -d \"$ROOTFS\" ] || [ -L \"$ROOTFS\" ]; then\n";
    ss << "  echo \"[BOOT] FATAL: Invalid or symlinked ROOTFS='$ROOTFS'\" >&2\n";
    ss << "  exit 78\n";
    ss << "fi\n";
    ss << "PID_FILE=\"$ROOTFS/tmp/hypervm_init.pid\"\n";
    ss << "LOGCAT_PID_FILE=\"$ROOTFS/tmp/hypervm_logcat.pid\"\n";
    ss << "if [ -n \"$LOG_FILE\" ] && [ ! -L \"$LOG_FILE\" ]; then exec >> \"$LOG_FILE\" 2>&1; fi\n";
    ss << "log_step() { echo \"[$(date '+%Y-%m-%d %H:%M:%S')] [BOOT] $1\"; }\n";
    ss << "log_step \"Starting container boot script (root=" << (use_root ? 1 : 0)
       << ", cpu_mask=" << cpu_mask << ", ram_mb=" << config.ram_mb << ", egl=" << egl_tag << ")\"\n";

    if (use_root) {
        ss << "if ! command -v unshare >/dev/null 2>&1; then\n";
        ss << "  log_step \"FATAL: Mandatory unshare binary missing for namespace isolation\"\n";
        ss << "  exit 78\n";
        ss << "fi\n";
        ss << "if [ -L \"$ROOTFS/proc\" ] || [ -L \"$ROOTFS/sys\" ] || [ -L \"$ROOTFS/dev\" ] || [ -L \"$ROOTFS/data\" ]; then\n";
        ss << "  log_step \"FATAL: Refusing symlinked /proc, /sys, /dev, or /data inside rootfs\"\n";
        ss << "  exit 78\n";
        ss << "fi\n";
        ss << "if [ ! -x \"$ROOTFS/system/bin/hypervm_binderd\" ]; then\n";
        ss << "  log_step \"FATAL: hypervm_binderd missing for mandatory seccomp enforcement\"\n";
        ss << "  exit 126\n";
        ss << "fi\n";

        ss << "INIT_BIN=\"/init\"\n";
        ss << "if [ ! -x \"$ROOTFS/init\" ] && [ -x \"$ROOTFS/system/bin/init\" ]; then INIT_BIN=\"/system/bin/init\"; fi\n";
        ss << "if [ ! -e \"$ROOTFS$INIT_BIN\" ]; then\n";
        ss << "  log_step \"FATAL: Guest init binary missing at $ROOTFS$INIT_BIN\"\n";
        ss << "  exit 2\n";
        ss << "fi\n";

        ss << "log_step \"Entering mandatory isolated mount/pid/ipc/uts namespaces...\"\n";
        ss << "taskset " << cpu_mask << " unshare --mount --pid --ipc --uts --fork /system/bin/sh -c '\n";
        ss << "set -e\n";
        ss << "ROOTFS=\"$1\"; LOG_FILE=\"$2\"; INIT_BIN=\"$3\"; PID_FILE=\"$4\"; LOGCAT_PID_FILE=\"$5\"\n";
        ss << "mount --make-rprivate / 2>/dev/null || true\n";
        ss << "mount -t proc proc \"$ROOTFS/proc\"\n";
        ss << "mount -t sysfs sysfs \"$ROOTFS/sys\"\n";
        ss << "mkdir -p \"$ROOTFS/dev/pts\"\n";
        ss << "if [ ! -L \"$ROOTFS/dev/pts\" ]; then mount -t devpts devpts \"$ROOTFS/dev/pts\"; fi\n";
        ss << "for devnode in null zero urandom random ashmem binder hwbinder vndbinder; do\n";
        ss << "  if [ -e \"/dev/$devnode\" ] && [ ! -L \"$ROOTFS/dev/$devnode\" ]; then\n";
        ss << "    touch \"$ROOTFS/dev/$devnode\"\n";
        ss << "    mount --bind \"/dev/$devnode\" \"$ROOTFS/dev/$devnode\"\n";
        ss << "  fi\n";
        ss << "done\n";
        if (config.anti_lag_swap) {
            ss << "if [ ! -e \"$ROOTFS/data/hypervm_swap.img\" ] && [ ! -L \"$ROOTFS/data/hypervm_swap.img\" ]; then\n";
            ss << "  dd if=/dev/zero of=\"$ROOTFS/data/hypervm_swap.img\" bs=1M count=512 2>/dev/null || true\n";
            ss << "  mkswap \"$ROOTFS/data/hypervm_swap.img\" 2>/dev/null || true\n";
            ss << "fi\n";
            ss << "if [ -f \"$ROOTFS/data/hypervm_swap.img\" ] && [ ! -L \"$ROOTFS/data/hypervm_swap.img\" ]; then\n";
            ss << "  swapon \"$ROOTFS/data/hypervm_swap.img\" 2>/dev/null || true\n";
            ss << "fi\n";
        }
        ss << "export HYPERVM_SECCOMP=1 HYPERVM_STRICT_SANDBOX=1 HYPERVM_PROOT=0\n";
        ss << "chroot \"$ROOTFS\" /system/bin/hypervm_binderd --seccomp-exec -- \"$INIT_BIN\" >> \"$LOG_FILE\" 2>&1 &\n";
        ss << "INNER_PID=$!\n";
        ss << "echo \"$INNER_PID\" > \"$PID_FILE\"\n";
        ss << "(\n";
        ss << "  sleep 2\n";
        ss << "  if [ -x \"$ROOTFS/system/bin/logcat\" ]; then\n";
        ss << "    chroot \"$ROOTFS\" /system/bin/hypervm_binderd --seccomp-exec -- /system/bin/logcat -v threadtime >> \"$LOG_FILE\" 2>&1 &\n";
        ss << "    echo $! > \"$LOGCAT_PID_FILE\"\n";
        ss << "  fi\n";
        ss << "  I=0\n";
        ss << "  while [ $I -lt 45 ]; do\n";
        ss << "    if chroot \"$ROOTFS\" /system/bin/hypervm_binderd --seccomp-exec -- /system/bin/pm path android >/dev/null 2>&1; then\n";
        ss << "      for apk in \"$ROOTFS\"/data/hypervm/apk_queue/*.apk; do\n";
        ss << "        if [ -f \"$apk\" ] && [ ! -L \"$apk\" ]; then\n";
        ss << "          BNAME=$(basename \"$apk\")\n";
        ss << "          chroot \"$ROOTFS\" /system/bin/hypervm_binderd --seccomp-exec -- /system/bin/pm install -r -d \"/data/hypervm/apk_queue/$BNAME\" >> \"$LOG_FILE\" 2>&1 && rm -f \"$apk\"\n";
        ss << "        fi\n";
        ss << "      done\n";
        ss << "      break\n";
        ss << "    fi\n";
        ss << "    sleep 2\n";
        ss << "    I=$((I+1))\n";
        ss << "  done\n";
        ss << ") &\n";
        ss << "wait \"$INNER_PID\"\n";
        ss << "exit $?\n";
        ss << "' _ \"$ROOTFS\" \"$LOG_FILE\" \"$INIT_BIN\" \"$PID_FILE\" \"$LOGCAT_PID_FILE\" >> \"$LOG_FILE\" 2>&1 &\n";
        ss << "INIT_PID=$!\n";
        ss << "echo \"$INIT_PID\" > \"$PID_FILE\"\n";
        ss << "log_step \"Isolated mount/pid/ipc/uts namespace supervisor started PID=$INIT_PID (seccomp whitelist enforced)\"\n";
        ss << "wait \"$INIT_PID\"\n";
        ss << "EXIT_CODE=$?\n";
        ss << "log_step \"ERROR: Isolated guest container exited with status=$EXIT_CODE\"\n";
        ss << "exit $EXIT_CODE\n";
    } else {
        const std::string proot_bin = config.native_lib_dir + "/libproot.so";
        const std::string proot_loader = config.native_lib_dir + "/libproot-loader.so";
        ss << "PROOT=\"" << proot_bin << "\"\n";
        ss << "PROOT_LOADER_PATH=\"" << proot_loader << "\"\n";
        ss << "if [ ! -e \"$ROOTFS/system/bin/sh\" ] && [ ! -e \"$ROOTFS/system/bin/mksh\" ]; then\n";
        ss << "  log_step \"ERROR: Guest rootfs missing /system/bin/sh\"\n";
        ss << "  exit 126\n";
        ss << "fi\n";
        ss << "if [ ! -x \"$ROOTFS/system/bin/hypervm_binderd\" ]; then\n";
        ss << "  log_step \"FATAL: hypervm_binderd missing for mandatory seccomp whitelist\"\n";
        ss << "  exit 126\n";
        ss << "fi\n";
        ss << "chmod 0755 \"$ROOTFS/system/bin/sh\" \"$ROOTFS/system/bin/mksh\" "
           << "\"$ROOTFS/system/bin/hypervm_binderd\" \"$ROOTFS/system/bin/servicemanager\" "
           << "\"$ROOTFS/system/bin/hwservicemanager\" \"$ROOTFS/system/bin/vndservicemanager\" "
           << "\"$ROOTFS/vendor/bin/vndservicemanager\" \"$ROOTFS/system/bin/surfaceflinger\" "
           << "\"$ROOTFS/system/bin/app_process64\" "
           << "\"$ROOTFS\"/vendor/bin/hw/* \"$ROOTFS\"/system/vendor/bin/hw/* \"$ROOTFS\"/system/bin/hw/* 2>/dev/null || true\n";

        // Selective /dev binds strictly needed inside guest + virtual binder placeholder files
        ss << "DEV_BINDS=\"\"\n";
        ss << "for devnode in null zero urandom random ashmem ptmx tty; do\n";
        ss << "  if [ -e \"/dev/$devnode\" ] && [ ! -L \"$ROOTFS/dev/$devnode\" ]; then\n";
        ss << "    touch \"$ROOTFS/dev/$devnode\" 2>/dev/null || true\n";
        ss << "    DEV_BINDS=\"$DEV_BINDS -b /dev/$devnode\"\n";
        ss << "  fi\n";
        ss << "done\n";
        ss << "for bnode in binder hwbinder vndbinder; do\n";
        ss << "  if [ ! -L \"$ROOTFS/dev/$bnode\" ]; then\n";
        ss << "    touch \"$ROOTFS/dev/$bnode\" 2>/dev/null || true\n";
        ss << "    chmod 0666 \"$ROOTFS/dev/$bnode\" 2>/dev/null || true\n";
        ss << "  fi\n";
        ss << "done\n";

        // Parse BOOTCLASSPATH, SYSTEMSERVERCLASSPATH, DEX2OATBOOTCLASSPATH & STANDALONE_SYSTEMSERVER_JARS from init.environ.rc
        ss << "GUEST_BCP=\"\"\n";
        ss << "GUEST_SSCP=\"\"\n";
        ss << "GUEST_DEXBCP=\"\"\n";
        ss << "GUEST_SSJARS=\"\"\n";
        ss << "if [ -f \"$ROOTFS/init.environ.rc\" ] && [ ! -L \"$ROOTFS/init.environ.rc\" ]; then\n";
        ss << "  GUEST_BCP=$(sed -n 's/^[[:space:]]*export[[:space:]][[:space:]]*BOOTCLASSPATH[[:space:]][[:space:]]*//p' \"$ROOTFS/init.environ.rc\" 2>/dev/null | head -n1 | tr -d '\\047\\042\\r')\n";
        ss << "  GUEST_SSCP=$(sed -n 's/^[[:space:]]*export[[:space:]][[:space:]]*SYSTEMSERVERCLASSPATH[[:space:]][[:space:]]*//p' \"$ROOTFS/init.environ.rc\" 2>/dev/null | head -n1 | tr -d '\\047\\042\\r')\n";
        ss << "  GUEST_DEXBCP=$(sed -n 's/^[[:space:]]*export[[:space:]][[:space:]]*DEX2OATBOOTCLASSPATH[[:space:]][[:space:]]*//p' \"$ROOTFS/init.environ.rc\" 2>/dev/null | head -n1 | tr -d '\\047\\042\\r')\n";
        ss << "  GUEST_SSJARS=$(sed -n 's/^[[:space:]]*export[[:space:]][[:space:]]*STANDALONE_SYSTEMSERVER_JARS[[:space:]][[:space:]]*//p' \"$ROOTFS/init.environ.rc\" 2>/dev/null | head -n1 | tr -d '\\047\\042\\r')\n";
        ss << "fi\n";
        ss << "if [ -z \"$GUEST_BCP\" ]; then\n";
        ss << "  GUEST_BCP=\"/system/framework/core-oj.jar:/system/framework/core-libart.jar:/system/framework/framework.jar:/system/framework/ext.jar:/system/framework/telephony-common.jar:/system/framework/voip-common.jar:/system/framework/ims-common.jar:/system/framework/apache-xml.jar\"\n";
        ss << "fi\n";

        // Probe kernel unprivileged namespace availability (user+mount+pid+ipc+uts)
        ss << "NS_WRAPPER=\"\"\n";
        ss << "if command -v unshare >/dev/null 2>&1; then\n";
        ss << "  if unshare --user --map-root-user --mount --pid --ipc --uts --fork /system/bin/sh -c 'exit 0' >/dev/null 2>&1; then\n";
        ss << "    NS_WRAPPER=\"unshare --user --map-root-user --mount --pid --ipc --uts --fork\"\n";
        ss << "    log_step \"Unprivileged mount/pid/ipc/user namespace isolation ACTIVE\"\n";
        ss << "  elif unshare -U -r -m -p -i -u -f /system/bin/sh -c 'exit 0' >/dev/null 2>&1; then\n";
        ss << "    NS_WRAPPER=\"unshare -U -r -m -p -i -u -f\"\n";
        ss << "    log_step \"Unprivileged mount/pid/ipc/user namespace isolation ACTIVE (short flags)\"\n";
        ss << "  else\n";
        ss << "    log_step \"Host kernel forbids unprivileged CLONE_NEWUSER; enforcing strict PRoot + seccomp whitelist + symlink confinement\"\n";
        ss << "  fi\n";
        ss << "fi\n";

        ss << "if [ -n \"$PROOT\" ] && [ -x \"$PROOT\" ]; then\n";
        ss << "  if [ ! -x \"$PROOT_LOADER_PATH\" ]; then\n";
        ss << "    log_step \"FATAL: PRoot loader ($PROOT_LOADER_PATH) is missing or not executable\"\n";
        ss << "    exit 126\n";
        ss << "  fi\n";
        ss << "  log_step \"Launching guest via proot ($PROOT, seccomp whitelist, symlink jail, userspace binderd + shims, " << egl_tag << " EGL)...\"\n";
        ss << "  GUEST_SH=\"/system/bin/sh\"\n";
        ss << "  if [ ! -e \"$ROOTFS/system/bin/sh\" ]; then GUEST_SH=\"/system/bin/mksh\"; fi\n";
        ss << "  env -i PATH=/system/bin:/vendor/bin "
           << "PROOT_TMP_DIR=\"$ROOTFS/tmp\" "
           << "PROOT_LOADER=\"$PROOT_LOADER_PATH\" "
           << "PROOT_NO_SECCOMP=1 "
           << "HYPERVM_STRICT_SANDBOX=1 "
           << "HYPERVM_SECCOMP=1 "
           << "HYPERVM_PROOT=1 "
           << "/system/bin/sh -c 'exec \"$@\"' _ $NS_WRAPPER \"$PROOT\" --kill-on-exit -0 -r \"$ROOTFS\" $DEV_BINDS -b /proc -b /sys -w / "
           << "/system/bin/hypervm_binderd --seccomp-exec --proot-mode -- "
           << "\"$GUEST_SH\" -c \"export ANDROID_ROOT=/system ANDROID_DATA=/data ANDROID_STORAGE=/storage "
           << "ANDROID_ASSETS=/system/app ASEC_MOUNTPOINT=/mnt/asec "
           << "HYPERVM_STRICT_SANDBOX=1 HYPERVM_SECCOMP=1 HYPERVM_PROOT=1 "
           << "BOOTCLASSPATH='$GUEST_BCP' SYSTEMSERVERCLASSPATH='$GUEST_SSCP' "
           << "DEX2OATBOOTCLASSPATH='$GUEST_DEXBCP' STANDALONE_SYSTEMSERVER_JARS='$GUEST_SSJARS' "
           << "PATH=/sbin:/system/bin:/system/xbin:/vendor/bin "
           << "LD_LIBRARY_PATH=/system/lib64:/system/lib64/egl:/system/lib64/vndk-28:/system/lib64/vndk-sp-28:/system/lib64/vndk-29:/system/lib64/vndk-30:/system/lib64/vndk-31:/system/lib64/vndk-32:/vendor/lib64:/vendor/lib64/egl:/vendor/lib64/hw:/system/vendor/lib64:/system/vendor/lib64/egl:/system/vendor/lib64/hw:/system/lib64/hw:/apex/com.android.runtime/lib64:/apex/com.android.art/lib64:/apex/com.android.i18n/lib64:/apex/com.android.conscrypt/lib64; "
           << "echo '[GUEST] Starting hypervm_binderd (userspace /dev/binder,/dev/hwbinder,/dev/vndbinder, seccomp=ON)...'; "
           << "/system/bin/hypervm_binderd --daemon & BD_PID=\\$!; "
           << "I=0; while [ ! -e /dev/socket/hypervm_binder ] && [ \\$I -lt 40 ]; do sleep 0.1; I=\\$((I+1)); done; "
           << "if [ -f /system/lib64/libhypervm_shims.so ]; then export LD_PRELOAD=/system/lib64/libhypervm_shims.so; fi; "
           << "echo '[GUEST] Starting servicemanager, hwservicemanager, vndservicemanager...'; "
           << "/system/bin/servicemanager & SM_PID=\\$!; "
           << "if [ -x /system/bin/hwservicemanager ]; then /system/bin/hwservicemanager & HWSM_PID=\\$!; "
           << "elif [ -x /vendor/bin/hwservicemanager ]; then /vendor/bin/hwservicemanager & HWSM_PID=\\$!; fi; "
           << "if [ -x /system/bin/vndservicemanager ]; then /system/bin/vndservicemanager & VNDSM_PID=\\$!; "
           << "elif [ -x /vendor/bin/vndservicemanager ]; then /vendor/bin/vndservicemanager & VNDSM_PID=\\$!; "
           << "else echo '[GUEST] INFO: vndservicemanager not present in ROM'; fi; "
           << "I=0; while [ \\$I -lt 15 ]; do "
           << "if kill -0 \\$SM_PID 2>/dev/null && ( [ -z \\\"\\$HWSM_PID\\\" ] || kill -0 \\$HWSM_PID 2>/dev/null ); then "
           << "if [ \\$I -ge 6 ]; then break; fi; fi; sleep 0.1; I=\\$((I+1)); done; "
           << (config.share_wifi
                ? "if [ -x /system/bin/netd ]; then echo '[GUEST] Starting netd (virtual Wi-Fi bridge)...'; "
                  "/system/bin/hypervm_binderd --exec-socket /dev/socket/netd ANDROID_SOCKET_netd "
                  "--exec-socket /dev/socket/dnsproxyd ANDROID_SOCKET_dnsproxyd "
                  "--exec-socket /dev/socket/fwmarkd ANDROID_SOCKET_fwmarkd "
                  "--exec-socket /dev/socket/mdns ANDROID_SOCKET_mdns "
                  "--seccomp-exec --proot-mode -- /system/bin/netd & fi; "
                : "")
           << "echo '[GUEST] Broker check: SM='\\$(kill -0 \\$SM_PID 2>/dev/null && echo UP || echo DOWN)' HWSM='\\$(kill -0 \\$HWSM_PID 2>/dev/null && echo UP || echo DOWN); "
           << "for hal in /vendor/bin/hw/android.hardware.configstore@1.1-service /vendor/bin/hw/android.hardware.configstore@1.0-service /system/vendor/bin/hw/android.hardware.configstore@1.1-service /system/vendor/bin/hw/android.hardware.configstore@1.0-service /system/bin/hw/android.hardware.configstore@1.1-service /system/bin/hw/android.hardware.configstore@1.0-service; do "
           << "if [ -x \\\"\\$hal\\\" ]; then echo '[GUEST] Starting HAL '\\\"\\$hal\\\"; \\\"\\$hal\\\" & break; fi; done; "
           << "for hal in /vendor/bin/hw/android.hardware.graphics.allocator@2.0-service /system/vendor/bin/hw/android.hardware.graphics.allocator@2.0-service /system/bin/hw/android.hardware.graphics.allocator@2.0-service /vendor/bin/hw/android.hardware.graphics.allocator@3.0-service /vendor/bin/hw/android.hardware.graphics.allocator@4.0-service; do "
           << "if [ -x \\\"\\$hal\\\" ]; then echo '[GUEST] Starting HAL '\\\"\\$hal\\\"; \\\"\\$hal\\\" & break; fi; done; "
           << "for hal in /vendor/bin/hw/android.hardware.graphics.composer@2.1-service /system/vendor/bin/hw/android.hardware.graphics.composer@2.1-service /system/bin/hw/android.hardware.graphics.composer@2.1-service /vendor/bin/hw/android.hardware.graphics.composer@2.2-service /vendor/bin/hw/android.hardware.graphics.composer@2.3-service /vendor/bin/hw/android.hardware.graphics.composer@2.4-service; do "
           << "if [ -x \\\"\\$hal\\\" ]; then echo '[GUEST] Starting HAL '\\\"\\$hal\\\"; \\\"\\$hal\\\" & break; fi; done; "
           << "sleep 0.4; "
           << "echo '[GUEST] Starting surfaceflinger...'; /system/bin/surfaceflinger & SF_PID=\\$!; "
           << "sleep 0.5; "
           << "echo '[GUEST] Starting zygote (app_process64 + ANDROID_SOCKET_zygote)...'; "
           << "/system/bin/hypervm_binderd --exec-socket /dev/socket/zygote ANDROID_SOCKET_zygote --seccomp-exec --proot-mode -- /system/bin/app_process64 -Xzygote /system/bin --zygote --start-system-server & ZY_PID=\\$!; "
           << "(I=0; while [ \\$I -lt 45 ]; do "
           << "if /system/bin/pm path android >/dev/null 2>&1; then "
           << "for apk in /data/hypervm/apk_queue/*.apk; do "
           << "if [ -f \\\"\\$apk\\\" ] && [ ! -L \\\"\\$apk\\\" ]; then echo '[GUEST] Installing queued APK '\\\"\\$apk\\\"; /system/bin/pm install -r -d \\\"\\$apk\\\" && rm -f \\\"\\$apk\\\"; fi; "
           << "done; break; fi; sleep 2; I=\\$((I+1)); done) & "
           << "(sleep 1; echo '[GUEST] Daemon status (1s): SF='\\$(kill -0 \\$SF_PID 2>/dev/null && echo UP || echo DOWN)' ZYGOTE='\\$(kill -0 \\$ZY_PID 2>/dev/null && echo UP || echo DOWN); "
           << "sleep 2; echo '[GUEST] Daemon status (3s): SF='\\$(kill -0 \\$SF_PID 2>/dev/null && echo UP || echo DOWN)' ZYGOTE='\\$(kill -0 \\$ZY_PID 2>/dev/null && echo UP || echo DOWN)) & "
           << "wait \\$ZY_PID; ZY_RC=\\$?; "
           << "echo '[GUEST] app_process64 exited with code='\\$ZY_RC; "
           << "wait\" "
           << ">> \"$LOG_FILE\" 2>&1 &\n";
        ss << "  INIT_PID=$!\n";
        ss << "  echo \"$INIT_PID\" > \"$PID_FILE\"\n";
        ss << "  log_step \"proot supervisor started PID=$INIT_PID\"\n";
        ss << "  wait \"$INIT_PID\"\n";
        ss << "  EXIT_CODE=$?\n";
        ss << "  log_step \"ERROR: proot exited with status=$EXIT_CODE\"\n";
        ss << "  exit $EXIT_CODE\n";
        ss << "else\n";
        ss << "  log_step \"ERROR: Host lacks root and proot binary ($PROOT) is missing\"\n";
        ss << "  exit 127\n";
        ss << "fi\n";
    }

    int err = 0;
    std::string script_path;
    ResolveParentInsideRootfsNoFollow(r, "tmp/hypervm_boot.sh", true, 0755, &script_path);
    if (!WriteFileInsideRootfsNoFollow(r, "tmp/hypervm_boot.sh", ss.str(), 0755, true, &err)) {
        LogDiagnostic("ERROR", "Failed writing boot script %s (errno=%d: %s)",
                      script_path.c_str(), err, std::strerror(err));
        return "";
    }
    return script_path;
}

bool VmEngine::StartVm(const VmLaunchConfig& config) {
    if (running_.load()) {
        StopVm();
    }

    if (!IsValidVmId(config.vm_id) ||
        !IsValidConfinedRootfs(config.rootfs_path) ||
        !IsValidNativeLibDir(config.native_lib_dir)) {
        LogDiagnostic("ERROR", "Refused VM start: unconfined rootfs or invalid parameters");
        return false;
    }

    active_config_ = config;
    active_config_.rootfs_path = NormalizeSlashes(config.rootfs_path);
    unexpected_exit_.store(false);
    RotateAndPrepareLogFile(active_config_.vm_id, active_config_.rootfs_path, active_config_.logs_dir);

    const bool has_root = CheckHostRoot();
    LogDiagnostic("INFO", "=== HyperVM Boot Session Start ===");
    LogDiagnostic("INFO", "vm_id=%s rootfs=%s host_root=%d cpu=%u ram_mb=%u res=%ux%u fps=%u",
                  active_config_.vm_id.c_str(), active_config_.rootfs_path.c_str(), has_root ? 1 : 0,
                  active_config_.cpu_cores, active_config_.ram_mb,
                  active_config_.width, active_config_.height, active_config_.fps);

    if (!PrepareGuestEnvironment(active_config_)) {
        LogDiagnostic("ERROR", "PrepareGuestEnvironment failed — aborting VM launch");
        return false;
    }

    const std::string boot_script = BuildContainerBootScript(active_config_, has_root);
    if (boot_script.empty()) {
        LogDiagnostic("ERROR", "BuildContainerBootScript failed — aborting VM launch");
        return false;
    }
    const std::string su_bin = FindSuBinary();

    pid_t pid = fork();
    if (pid < 0) {
        const int err = errno;
        LogDiagnostic("ERROR", "fork() failed starting VM (errno=%d: %s)", err, std::strerror(err));
        return false;
    }

    if (pid == 0) {
        // Place the container supervisor and all non-root PRoot descendants in their own process group
        setpgid(0, 0);
        // Redirect child stdout & stderr directly into active_log_path_
        if (!active_log_path_.empty()) {
            int log_fd = open(active_log_path_.c_str(), O_CREAT | O_WRONLY | O_APPEND | O_NOFOLLOW, 0666);
            if (log_fd >= 0) {
                dup2(log_fd, STDOUT_FILENO);
                dup2(log_fd, STDERR_FILENO);
                close(log_fd);
            }
        }
        CloseInheritedFdsAbove(2);
        if (has_root) {
            if (!su_bin.empty()) {
                execl(su_bin.c_str(), "su", "-c", boot_script.c_str(), nullptr);
            } else if (access("/data/adb/magisk/magisk64", X_OK) == 0) {
                execl("/data/adb/magisk/magisk64", "magisk64", "su", "-c", boot_script.c_str(), nullptr);
            }
            execlp("su", "su", "-c", boot_script.c_str(), nullptr);
        } else {
            execlp("/system/bin/sh", "sh", boot_script.c_str(), nullptr);
        }
        _exit(127);
    }

    container_pid_.store(pid);
    running_.store(true);
    start_epoch_sec_ = EpochSeconds();
    graphics_.StartRenderLoop();

    LogDiagnostic("INFO", "Container supervisor forked PID=%d (log=%s)",
                  pid, active_log_path_.c_str());
    return true;
}

bool VmEngine::StopVm() {
    graphics_.StopRenderLoop();
    input_.Shutdown();

    if (!running_.exchange(false)) {
        return true;
    }

    LogDiagnostic("INFO", "Stopping HyperVM container...");

    pid_t inner_pid = -1;
    pid_t logcat_pid = -1;
    const std::string r = NormalizeSlashes(active_config_.rootfs_path);
    if (IsValidConfinedRootfs(r)) {
        std::string pid_raw;
        std::string logcat_raw;
        if (ReadFileInsideRootfsNoFollow(r, "tmp/hypervm_init.pid", &pid_raw)) {
            inner_pid = static_cast<pid_t>(std::strtol(pid_raw.c_str(), nullptr, 10));
        }
        if (ReadFileInsideRootfsNoFollow(r, "tmp/hypervm_logcat.pid", &logcat_raw)) {
            logcat_pid = static_cast<pid_t>(std::strtol(logcat_raw.c_str(), nullptr, 10));
        }

        if (CheckHostRoot()) {
            std::ostringstream cleanup;
            if (logcat_pid > 1) {
                cleanup << "kill -9 " << logcat_pid << " 2>/dev/null || true; ";
            }
            if (inner_pid > 1) {
                cleanup << "kill -9 " << inner_pid << " 2>/dev/null || true; ";
            }
            cleanup << "swapoff \"" << r << "/data/hypervm_swap.img\" 2>/dev/null || true; ";
            cleanup << "umount -l \"" << r << "/dev/pts\" 2>/dev/null || true; ";
            cleanup << "umount -l \"" << r << "/proc\" 2>/dev/null || true; ";
            cleanup << "umount -l \"" << r << "/sys\" 2>/dev/null || true; ";
            ExecuteRootCommand(cleanup.str());
        }
    }

    pid_t host_pid = container_pid_.exchange(-1);
    if (host_pid > 1) {
        // Gracefully signal the entire container process group and recorded inner PRoot/logcat PIDs
        kill(-host_pid, SIGTERM);
        kill(host_pid, SIGTERM);
        if (inner_pid > 1 && inner_pid != host_pid) {
            kill(inner_pid, SIGTERM);
        }
        if (logcat_pid > 1 && logcat_pid != host_pid && logcat_pid != inner_pid) {
            kill(logcat_pid, SIGTERM);
        }

        int status = 0;
        pid_t reaped = waitpid(host_pid, &status, WNOHANG);
        if (reaped == 0) {
            usleep(150000);
            kill(-host_pid, SIGKILL);
            kill(host_pid, SIGKILL);
            if (inner_pid > 1 && inner_pid != host_pid) {
                kill(inner_pid, SIGKILL);
            }
            if (logcat_pid > 1 && logcat_pid != host_pid && logcat_pid != inner_pid) {
                kill(logcat_pid, SIGKILL);
            }
            waitpid(host_pid, &status, 0);
        }
    }

    if (IsValidConfinedRootfs(r)) {
        std::string stale_pid;
        if (ResolveParentInsideRootfsNoFollow(r, "tmp/hypervm_init.pid", false, 0755, &stale_pid)) {
            unlink(stale_pid.c_str());
        }
        if (ResolveParentInsideRootfsNoFollow(r, "tmp/hypervm_logcat.pid", false, 0755, &stale_pid)) {
            unlink(stale_pid.c_str());
        }
    }
    LogDiagnostic("INFO", "HyperVM stopped cleanly.");
    return true;
}

bool VmEngine::SetGuestRootEnabled(bool enabled) {
    if (!IsValidConfinedRootfs(active_config_.rootfs_path)) return false;
    active_config_.root_enabled = enabled;
    std::string prop_content;
    ReadFileInsideRootfsNoFollow(active_config_.rootfs_path, "data/local/hypervm_runtime.prop", &prop_content);
    prop_content += std::string("persist.hypervm.root=") + (enabled ? "1\n" : "0\n");
    WriteFileInsideRootfsNoFollow(active_config_.rootfs_path, "data/local/hypervm_runtime.prop", prop_content, 0644, true, nullptr);

    if (running_.load() && CheckHostRoot()) {
        std::ostringstream cmd;
        cmd << "chroot \"" << NormalizeSlashes(active_config_.rootfs_path)
            << "\" /system/bin/setprop persist.hypervm.root " << (enabled ? "1" : "0");
        return ExecuteRootCommand(cmd.str());
    }
    return true;
}

bool VmEngine::PushFileToGuest(const std::string& host_file, const std::string& guest_rel_dest) {
    if (!IsValidConfinedRootfs(active_config_.rootfs_path) || guest_rel_dest.empty()) return false;
    if (!IsAllowedStagedHostFile(host_file, active_config_.rootfs_path)) {
        LogDiagnostic("ERROR", "PushFileToGuest refused unconfined or symlink host file: %s", host_file.c_str());
        return false;
    }
    if (guest_rel_dest.front() == '/' || HasDotDotSegment(guest_rel_dest)) return false;

    std::string normalized_rel = guest_rel_dest;
    if (normalized_rel == "sdcard") {
        normalized_rel = "storage/emulated/0";
    } else if (normalized_rel.rfind("sdcard/", 0) == 0) {
        normalized_rel = "storage/emulated/0/" + normalized_rel.substr(7);
    }

    int err = 0;
    if (!CopyFileInsideRootfsNoFollow(host_file, active_config_.rootfs_path, normalized_rel, 0644, true, &err)) {
        LogDiagnostic("ERROR", "PushFileToGuest failed %s -> %s (errno=%d: %s)",
                      host_file.c_str(), normalized_rel.c_str(), err, std::strerror(err));
        return false;
    }
    return true;
}

bool VmEngine::InstallApkInGuest(const std::string& host_apk_path) {
    if (!IsValidConfinedRootfs(active_config_.rootfs_path)) return false;
    if (!IsAllowedStagedHostFile(host_apk_path, active_config_.rootfs_path)) {
        LogDiagnostic("ERROR", "InstallApkInGuest refused unconfined APK path: %s", host_apk_path.c_str());
        return false;
    }

    const std::string r = NormalizeSlashes(active_config_.rootfs_path);
    EnsureDirInsideRootfsNoFollow(r, "data/hypervm/apk_queue", 0777);
    EnsureDirInsideRootfsNoFollow(r, "data/local/tmp", 0771);

    const size_t slash = host_apk_path.find_last_of('/');
    std::string raw_name = (slash != std::string::npos) ? host_apk_path.substr(slash + 1) : host_apk_path;
    for (char& ch : raw_name) {
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
              ch == '.' || ch == '_' || ch == '-')) {
            ch = '_';
        }
    }
    if (raw_name.empty() || raw_name == "." || raw_name == "..") raw_name = "app.apk";

    const std::string queued_rel = "data/hypervm/apk_queue/" + raw_name;
    const std::string staged_rel = "data/local/tmp/hypervm_install.apk";

    int err = 0;
    if (!CopyFileInsideRootfsNoFollow(host_apk_path, r, queued_rel, 0644, true, &err)) {
        LogDiagnostic("ERROR", "InstallApkInGuest queue copy failed (errno=%d: %s)",
                      err, std::strerror(err));
        return false;
    }
    CopyFileInsideRootfsNoFollow(host_apk_path, r, staged_rel, 0644, true, nullptr);

    std::string queued_abs;
    std::string staged_abs;
    ResolveParentInsideRootfsNoFollow(r, queued_rel, false, 0755, &queued_abs);
    ResolveParentInsideRootfsNoFollow(r, staged_rel, false, 0755, &staged_abs);

    if (!running_.load()) {
        return false;
    }

    if (CheckHostRoot()) {
        std::ostringstream cmd;
        cmd << "chroot \"" << r << "\" /system/bin/pm install -r -d /" << queued_rel;
        if (ExecuteRootCommand(cmd.str())) {
            unlink(queued_abs.c_str());
            unlink(staged_abs.c_str());
            LogDiagnostic("INFO", "Installed APK live in rooted guest: %s", raw_name.c_str());
            return true;
        }
        return false;
    }

    if (!IsValidNativeLibDir(active_config_.native_lib_dir)) {
        return false;
    }

    // Unrooted PRoot mode: execute `pm install` inside the guest rootfs via bundled proot + shims
    const std::string proot_bin = active_config_.native_lib_dir + "/libproot.so";
    const std::string proot_loader = active_config_.native_lib_dir + "/libproot-loader.so";
    if (access(proot_bin.c_str(), X_OK) != 0) {
        return false;
    }

    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        CloseInheritedFdsAbove(2);
        setenv("PROOT_TMP_DIR", (r + "/tmp").c_str(), 1);
        setenv("PROOT_LOADER", proot_loader.c_str(), 1);
        setenv("PROOT_NO_SECCOMP", "1", 1);
        setenv("HYPERVM_STRICT_SANDBOX", "1", 1);
        setenv("HYPERVM_SECCOMP", "1", 1);
        setenv("HYPERVM_PROOT", "1", 1);
        std::ostringstream inner;
        inner << "export ANDROID_ROOT=/system ANDROID_DATA=/data PATH=/sbin:/system/bin:/system/xbin:/vendor/bin "
              << "HYPERVM_STRICT_SANDBOX=1 HYPERVM_SECCOMP=1 HYPERVM_PROOT=1 "
              << "LD_LIBRARY_PATH=/system/lib64:/system/lib64/egl:/system/lib64/vndk-28:/vendor/lib64:/vendor/lib64/egl:/system/lib64/hw:/apex/com.android.runtime/lib64; "
              << "if [ -f /init.environ.rc ]; then "
              << "GUEST_BCP=$(sed -n 's/^[[:space:]]*export[[:space:]][[:space:]]*BOOTCLASSPATH[[:space:]][[:space:]]*//p' /init.environ.rc 2>/dev/null | head -n1 | tr -d '\\047\\042\\r'); "
              << "GUEST_SSCP=$(sed -n 's/^[[:space:]]*export[[:space:]][[:space:]]*SYSTEMSERVERCLASSPATH[[:space:]][[:space:]]*//p' /init.environ.rc 2>/dev/null | head -n1 | tr -d '\\047\\042\\r'); "
              << "export BOOTCLASSPATH=\"$GUEST_BCP\" SYSTEMSERVERCLASSPATH=\"$GUEST_SSCP\"; fi; "
              << "if [ -z \"$BOOTCLASSPATH\" ]; then "
              << "export BOOTCLASSPATH=/system/framework/core-oj.jar:/system/framework/core-libart.jar:/system/framework/framework.jar:/system/framework/ext.jar; fi; "
              << "if [ -f /system/lib64/libhypervm_shims.so ]; then export LD_PRELOAD=/system/lib64/libhypervm_shims.so; fi; "
              << "/system/bin/pm install -r -d /" << queued_rel;
        const std::string sh_path = FileExistsRegularNoFollow(r, "system/bin/sh")
                                  ? "/system/bin/sh"
                                  : "/system/bin/mksh";
        const std::string inner_str = inner.str();
        std::vector<const char*> argv_exec = {
            proot_bin.c_str(), "--kill-on-exit", "-0", "-r", r.c_str(),
            "-b", "/proc", "-b", "/sys"
        };
        const char* devs[] = {"/dev/null", "/dev/zero", "/dev/urandom", "/dev/ashmem"};
        for (const char* d : devs) {
            if (access(d, F_OK) == 0) {
                argv_exec.push_back("-b");
                argv_exec.push_back(d);
            }
        }
        argv_exec.push_back("-w");
        argv_exec.push_back("/");
        argv_exec.push_back("/system/bin/hypervm_binderd");
        argv_exec.push_back("--seccomp-exec");
        argv_exec.push_back("--proot-mode");
        argv_exec.push_back("--");
        argv_exec.push_back(sh_path.c_str());
        argv_exec.push_back("-c");
        argv_exec.push_back(inner_str.c_str());
        argv_exec.push_back(nullptr);
        execv(proot_bin.c_str(), const_cast<char* const*>(argv_exec.data()));
        _exit(127);
    }

    // Wait up to 12 seconds for live `pm install`; if PackageManager isn't ready yet, leave queued!
    for (int i = 0; i < 60; ++i) {
        int status = 0;
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) {
            if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
                unlink(queued_abs.c_str());
                unlink(staged_abs.c_str());
                LogDiagnostic("INFO", "Installed APK live via PRoot pm: %s", raw_name.c_str());
                return true;
            }
            LogDiagnostic("INFO", "Live PRoot pm install deferred to boot queue (%s)", raw_name.c_str());
            return false;
        }
        usleep(200000);
    }
    kill(pid, SIGTERM);
    waitpid(pid, nullptr, 0);
    LogDiagnostic("INFO", "Live PRoot pm timed out; APK stays queued for boot install (%s)", raw_name.c_str());
    return false;
}

bool VmEngine::CaptureScreenshot(const std::string& out_ppm_path, uint32_t* w, uint32_t* h) {
    if (!IsValidScreenshotPath(out_ppm_path)) {
        LogDiagnostic("ERROR", "CaptureScreenshot refused unconfined path: %s", out_ppm_path.c_str());
        return false;
    }
    return graphics_.CaptureFrameRgba(out_ppm_path, w, h);
}

VmRuntimeStats VmEngine::GetStats() {
    if (running_.load()) {
        const pid_t pid = container_pid_.load();
        if (pid > 0) {
            int status = 0;
            const pid_t exited = waitpid(pid, &status, WNOHANG);
            if (exited == pid) {
                running_.store(false);
                unexpected_exit_.store(true);
                container_pid_.store(-1);
                if (WIFEXITED(status)) {
                    LogDiagnostic("ERROR", "Container process PID=%d exited unexpectedly (code=%d)",
                                  pid, WEXITSTATUS(status));
                } else if (WIFSIGNALED(status)) {
                    LogDiagnostic("ERROR", "Container process PID=%d killed by signal=%d",
                                  pid, WTERMSIG(status));
                }
            }
        }
    }

    VmRuntimeStats stats{};
    stats.running = running_.load();
    stats.rooted_host = CheckHostRoot();
    stats.container_pid = container_pid_.load();
    stats.frame_seq = graphics_.CurrentFrameSeq();
    stats.uptime_sec = stats.running ? (EpochSeconds() - start_epoch_sec_) : 0;
    stats.unexpected_exit = unexpected_exit_.load();
    return stats;
}

} // namespace hypervm
