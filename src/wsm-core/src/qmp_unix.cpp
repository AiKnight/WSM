#include "wsm/qmp_unix.hpp"
#include "wsm/paths.hpp"

#include <winsock2.h>
#include <afunix.h>
#include <windows.h>

#include <chrono>
#include <cstring>
#include <mutex>
#include <fstream>
#include <sstream>

#pragma comment(lib, "ws2_32.lib")

namespace wsm::core {

QmpUnixClient::QmpUnixClient(std::string socket_path) : socket_path_(std::move(socket_path)) {
    if (socket_path_.empty()) {
        // WSM_QMP_SOCKET (dev aid): drive another VM, e.g. a test copy, with the same tools.
        char env[MAX_PATH] = {};
        DWORD n = GetEnvironmentVariableA("WSM_QMP_SOCKET", env, MAX_PATH);
        socket_path_ = (n > 0 && n < MAX_PATH) ? std::string(env, n)
                                               : resolve_wsm_root() + "\\runtime\\reims-ctl\\vms\\wsm-default\\qmp.sock";
    }
}

bool QmpUnixClient::execute(const std::string& json_cmd, std::string& response, uint32_t timeout_ms) const {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    SOCKET s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) {
        WSACleanup();
        return false;
    }

    DWORD to = timeout_ms;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&to), sizeof(to));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&to), sizeof(to));

    SOCKADDR_UN addr{};
    addr.sun_family = AF_UNIX;
    if (socket_path_.size() >= sizeof(addr.sun_path)) {
        closesocket(s);
        WSACleanup();
        return false;
    }
    std::memcpy(addr.sun_path, socket_path_.c_str(), socket_path_.size() + 1);

    if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        closesocket(s);
        WSACleanup();
        return false;
    }

    auto read_line = [&](std::string& line) -> bool {
        line.clear();
        char ch = 0;
        while (recv(s, &ch, 1, 0) == 1) {
            if (ch == '\n') return true;
            if (ch != '\r') line.push_back(ch);
            if (line.size() > 65536) break;
        }
        return !line.empty();
    };

    std::string line;
    if (!read_line(line)) { // QMP greeting
        closesocket(s);
        WSACleanup();
        return false;
    }

    const char* caps = "{\"execute\":\"qmp_capabilities\"}\n";
    send(s, caps, static_cast<int>(std::strlen(caps)), 0);
    read_line(line);

    std::string payload = json_cmd + "\n";
    send(s, payload.c_str(), static_cast<int>(payload.size()), 0);

    bool ok = false;
    for (int i = 0; i < 8; ++i) {
        if (!read_line(line)) break;
        if (line.find("\"return\"") != std::string::npos || line.find("\"error\"") != std::string::npos) {
            response = line;
            ok = (line.find("\"return\"") != std::string::npos);
            break;
        }
    }

    closesocket(s);
    WSACleanup();
    return ok;
}

bool QmpUnixClient::capture_screendump_ppm(const std::string& out_ppm_path, std::string& err) const {
    std::string escaped;
    for (char c : out_ppm_path) {
        if (c == '\\') escaped += "/";
        else escaped.push_back(c);
    }
    std::string resp;
    std::string cmd = "{\"execute\":\"screendump\",\"arguments\":{\"filename\":\"" + escaped + "\",\"device\":\"gfx\",\"head\":0,\"format\":\"ppm\"}}";
    if (!execute(cmd, resp, 5000)) {
        err = resp.empty() ? "QMP AF_UNIX screendump failed" : resp;
        return false;
    }
    return true;
}

bool QmpUnixClient::send_mouse_click(int32_t abs_x_32k, int32_t abs_y_32k, const std::string& button) const {
    std::string resp;
    std::ostringstream move_cmd;
    move_cmd << "{\"execute\":\"input-send-event\",\"arguments\":{\"device\":\"gfx\",\"head\":0,\"events\":["
             << "{\"type\":\"abs\",\"data\":{\"axis\":\"x\",\"value\":" << abs_x_32k << "}},"
             << "{\"type\":\"abs\",\"data\":{\"axis\":\"y\",\"value\":" << abs_y_32k << "}}"
             << "]}}";
    if (!execute(move_cmd.str(), resp, 1500)) return false;

    std::string down = "{\"execute\":\"input-send-event\",\"arguments\":{\"events\":[{\"type\":\"btn\",\"data\":{\"down\":true,\"button\":\"" + button + "\"}}]}}";
    std::string up   = "{\"execute\":\"input-send-event\",\"arguments\":{\"events\":[{\"type\":\"btn\",\"data\":{\"down\":false,\"button\":\"" + button + "\"}}]}}";
    execute(down, resp, 1500);
    Sleep(40);
    return execute(up, resp, 1500);
}

bool QmpUnixClient::send_key_qcode(const std::string& qcode) const {
    std::string resp;
    std::string cmd = "{\"execute\":\"send-key\",\"arguments\":{\"keys\":[{\"type\":\"qcode\",\"data\":\"" + qcode + "\"}],\"hold-time\":30}}";
    return execute(cmd, resp, 1500);
}

bool QmpUnixClient::type_ascii_text(const std::string& text) const {
    auto send_combo = [&](bool shift, const std::string& qcode) {
        std::string resp;
        std::string cmd = "{\"execute\":\"send-key\",\"arguments\":{\"keys\":[";
        if (shift) cmd += "{\"type\":\"qcode\",\"data\":\"shift\"},";
        cmd += "{\"type\":\"qcode\",\"data\":\"" + qcode + "\"}],\"hold-time\":25}}";
        execute(cmd, resp, 1500);
        Sleep(35);
    };

    for (char c : text) {
        if (c >= 'a' && c <= 'z') { send_combo(false, std::string(1, c)); }
        else if (c >= 'A' && c <= 'Z') { send_combo(true, std::string(1, static_cast<char>(c - 'A' + 'a'))); }
        else if (c >= '0' && c <= '9') { send_combo(false, std::string(1, c)); }
        else if (c == ' ')  send_combo(false, "spc");
        else if (c == '-')  send_combo(false, "minus");
        else if (c == '_')  send_combo(true,  "minus");
        else if (c == '=')  send_combo(false, "equal");
        else if (c == '+')  send_combo(true,  "equal");
        else if (c == '/')  send_combo(false, "slash");
        else if (c == '\\') send_combo(false, "backslash");
        else if (c == '.')  send_combo(false, "dot");
        else if (c == ',')  send_combo(false, "comma");
        else if (c == ':')  send_combo(true,  "semicolon");
        else if (c == ';')  send_combo(false, "semicolon");
        else if (c == '&')  send_combo(true,  "7");
        else if (c == '*')  send_combo(true,  "8");
        else if (c == '"')  send_combo(true,  "apostrophe");
        else if (c == '\'') send_combo(false, "apostrophe");
        else if (c == '\n') send_combo(false, "ret");
        else if (c == '\t') send_combo(false, "tab");
        else if (c == '|')  send_combo(true,  "backslash");
        else if (c == '!')  send_combo(true,  "1");
        else if (c == '@')  send_combo(true,  "2");
        else if (c == '#')  send_combo(true,  "3");
        else if (c == '$')  send_combo(true,  "4");
        else if (c == '%')  send_combo(true,  "5");
        else if (c == '^')  send_combo(true,  "6");
        else if (c == '(')  send_combo(true,  "9");
        else if (c == ')')  send_combo(true,  "0");
        else if (c == '<')  send_combo(true,  "comma");
        else if (c == '>')  send_combo(true,  "dot");
        else if (c == '?')  send_combo(true,  "slash");
        else if (c == '[')  send_combo(false, "bracket_left");
        else if (c == ']')  send_combo(false, "bracket_right");
        else if (c == '{')  send_combo(true,  "bracket_left");
        else if (c == '}')  send_combo(true,  "bracket_right");
        else if (c == '`')  send_combo(false, "grave_accent");
        else if (c == '~')  send_combo(true,  "grave_accent");
    }
    return true;
}

bool ppm_file_to_bmp_bytes(const std::string& ppm_path, std::vector<uint8_t>& out_bmp) {
    std::ifstream f(ppm_path, std::ios::binary);
    if (!f) return false;

    std::string magic;
    int width = 0, height = 0, maxval = 0;
    f >> magic >> width >> height >> maxval;
    if (magic != "P6" || width <= 0 || height <= 0 || width > 4096 || height > 4096 || maxval != 255) {
        return false;
    }
    f.get(); // consume single whitespace byte after maxval

    size_t rgb_size = static_cast<size_t>(width) * static_cast<size_t>(height) * 3u;
    std::vector<uint8_t> rgb(rgb_size);
    f.read(reinterpret_cast<char*>(rgb.data()), static_cast<std::streamsize>(rgb_size));
    if (!f) return false;

    // Downsample 2x if > 1280px wide for snappy embedded UI streaming over localhost
    int out_w = (width > 1280) ? width / 2 : width;
    int out_h = (width > 1280) ? height / 2 : height;
    int step = (width > 1280) ? 2 : 1;

    uint32_t row_stride = static_cast<uint32_t>((out_w * 3 + 3) & ~3);
    uint32_t img_size = row_stride * static_cast<uint32_t>(out_h);
    uint32_t file_size = 54u + img_size;

    out_bmp.assign(file_size, 0);
    out_bmp[0] = 'B'; out_bmp[1] = 'M';
    std::memcpy(&out_bmp[2], &file_size, 4);
    uint32_t off = 54;
    std::memcpy(&out_bmp[10], &off, 4);
    uint32_t hdr_sz = 40;
    std::memcpy(&out_bmp[14], &hdr_sz, 4);
    int32_t bw = out_w;
    int32_t bh = -out_h; // top-down BMP
    std::memcpy(&out_bmp[18], &bw, 4);
    std::memcpy(&out_bmp[22], &bh, 4);
    uint16_t planes = 1, bpp = 24;
    std::memcpy(&out_bmp[26], &planes, 2);
    std::memcpy(&out_bmp[28], &bpp, 2);
    std::memcpy(&out_bmp[34], &img_size, 4);

    for (int y = 0; y < out_h; ++y) {
        uint8_t* dst = &out_bmp[54u + static_cast<size_t>(y) * row_stride];
        const uint8_t* src_row = &rgb[static_cast<size_t>(y * step) * width * 3u];
        for (int x = 0; x < out_w; ++x) {
            const uint8_t* px = src_row + static_cast<size_t>(x * step) * 3u;
            dst[x * 3 + 0] = px[2]; // B
            dst[x * 3 + 1] = px[1]; // G
            dst[x * 3 + 2] = px[0]; // R
        }
    }
    return true;
}


// ---------------------------------------------------------------- QmpSession

namespace {
int64_t qmp_now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::once_flag g_wsa_once;
}

QmpSession::QmpSession(std::string own_socket, std::string fallback_socket)
    : own_(std::move(own_socket)), fallback_(std::move(fallback_socket)), mu_(new std::mutex) {
    std::call_once(g_wsa_once, [] { WSADATA w{}; WSAStartup(MAKEWORD(2, 2), &w); });
}

QmpSession::~QmpSession() {
    close();
    delete static_cast<std::mutex*>(mu_);
}

void QmpSession::close() {
    std::lock_guard<std::mutex> lk(*static_cast<std::mutex*>(mu_));
    if (sock_ != ~static_cast<uintptr_t>(0)) closesocket(static_cast<SOCKET>(sock_));
    sock_ = ~static_cast<uintptr_t>(0);
    buf_.clear();
}

bool QmpSession::read_line_locked(std::string& line) {
    for (;;) {
        size_t nl = buf_.find('\n');
        if (nl != std::string::npos) {
            line = buf_.substr(0, nl);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            buf_.erase(0, nl + 1);
            return true;
        }
        char tmp[8192];
        int n = recv(static_cast<SOCKET>(sock_), tmp, sizeof(tmp), 0);
        if (n <= 0) return false;
        buf_.append(tmp, static_cast<size_t>(n));
        if (buf_.size() > (1u << 20)) return false;
    }
}

bool QmpSession::connect_locked(uint32_t timeout_ms) {
    if (sock_ != ~static_cast<uintptr_t>(0)) return true;
    if (own_.empty() || qmp_now_ms() < retry_after_ms_) return false;
    SOCKET s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) return false;
    SOCKADDR_UN addr{};
    addr.sun_family = AF_UNIX;
    if (own_.size() >= sizeof(addr.sun_path)) { closesocket(s); return false; }
    std::memcpy(addr.sun_path, own_.c_str(), own_.size() + 1);
    DWORD to = timeout_ms;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&to), sizeof(to));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&to), sizeof(to));
    if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        closesocket(s);
        retry_after_ms_ = qmp_now_ms() + 2000;   // not there (older runtime profile, or stopped)
        return false;
    }
    sock_ = static_cast<uintptr_t>(s);
    buf_.clear();
    std::string line;
    const char* caps = "{\"execute\":\"qmp_capabilities\"}\n";
    if (!read_line_locked(line) || send(s, caps, static_cast<int>(std::strlen(caps)), 0) <= 0) {
        closesocket(s); sock_ = ~static_cast<uintptr_t>(0); return false;
    }
    while (read_line_locked(line)) {
        if (line.find("\"return\"") != std::string::npos) return true;
        if (line.find("\"error\"") != std::string::npos) break;
    }
    closesocket(s);
    sock_ = ~static_cast<uintptr_t>(0);
    return false;
}

bool QmpSession::execute(const std::string& json_cmd, std::string& response, uint32_t timeout_ms) {
    {
        std::lock_guard<std::mutex> lk(*static_cast<std::mutex*>(mu_));
        for (int attempt = 0; attempt < 2; ++attempt) {
            if (!connect_locked(timeout_ms)) break;
            DWORD to = timeout_ms;
            setsockopt(static_cast<SOCKET>(sock_), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&to), sizeof(to));
            std::string payload = json_cmd + "\n";
            bool sent = send(static_cast<SOCKET>(sock_), payload.c_str(), static_cast<int>(payload.size()), 0) > 0;
            std::string line;
            // Skip asynchronous events ({"event": ...}) until this command's reply.
            while (sent && read_line_locked(line)) {
                if (line.find("\"return\"") != std::string::npos || line.find("\"error\"") != std::string::npos) {
                    response = line;
                    return line.find("\"return\"") != std::string::npos;
                }
            }
            // Dropped (QEMU restarted, paused too long, timeout): reconnect once.
            closesocket(static_cast<SOCKET>(sock_));
            sock_ = ~static_cast<uintptr_t>(0);
            buf_.clear();
        }
    }
    return QmpUnixClient(fallback_).execute(json_cmd, response, timeout_ms);
}

bool QmpSession::capture_screendump_ppm(const std::string& out_ppm_path, std::string& err) {
    std::string escaped;
    for (char c : out_ppm_path) escaped.push_back(c == '\\' ? '/' : c);
    std::string resp;
    if (!execute("{\"execute\":\"screendump\",\"arguments\":{\"filename\":\"" + escaped +
                 "\",\"device\":\"gfx\",\"head\":0,\"format\":\"ppm\"}}", resp, 5000)) {
        err = resp.empty() ? "QMP screendump failed" : resp;
        return false;
    }
    return true;
}

} // namespace wsm::core
