#include "wsm/app_registry.hpp"
#include "wsm/guest_app_path.hpp"
#include "wsm/runtime_password.hpp"
#include "wsm/setup_assistant.hpp"
#include "wsm/diagnostic_output.hpp"
#include "wsm/reims_registry.hpp"
#include "wsm/ssh_private_key.hpp"
#include "wsm/qmp_unix.hpp"
#include <windows.h>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace wsm::runtime {
bool change_runtime_password_with_runner(const std::string&, const std::string&, std::string&,
                                         int (*)(const std::string&, const std::string&));
bool create_app_shortcuts_in(const std::string&, const std::string&, const std::string&,
                             const std::filesystem::path&, const std::filesystem::path&, std::string&);
}
namespace fs = std::filesystem;
static int guest_result = 0;
static int probe_result = 0;
static std::string captured_script;
int fake_guest(const std::string&, const std::string& script) {
    if (script == "exit 0\n") return probe_result;
    captured_script = script;
    if (const char* capture = std::getenv("WSM_TEST_CAPTURE_PATH")) std::ofstream(capture, std::ios::binary) << script;
    return guest_result;
}
#define CHECK(x) do { if (!(x)) { std::cerr << "Failed at line " << __LINE__ << ": " #x "\n"; return 1; } } while (0)

int main() {
    using namespace wsm::runtime;
    CHECK(is_guest_app_path("/Applications/Sketch.app"));
    CHECK(is_guest_app_path("/Applications/Alice's App (2).app"));
    CHECK(is_guest_app_path("/Applications/Glazba Čarobnjak.app"));
    CHECK(!is_guest_app_path("/Applications/../tmp/Not.app"));
    CHECK(!is_guest_app_path("/Applications/Bad\nName.app"));
    CHECK(!is_guest_app_path("/tmp/Not.app"));
    CHECK(guest_app_name("/Applications/Alice's App.app") == "Alice's App");
    CHECK(guest_shell_quote("a'b") == "'a'\\''b'");
    CHECK(guest_command_base64("hello") == "aGVsbG8=");

    const struct { const char* file; SetupAssistantStep step; int x, y; } screens[] = {
        {"country.ppm", SetupAssistantStep::Country, 0, 0},
        {"update.ppm", SetupAssistantStep::Update, 325, 414},
        {"account.ppm", SetupAssistantStep::Account, 335, 401},
        {"account_menu.ppm", SetupAssistantStep::AccountMenu, 335, 429},
        {"account_confirm.ppm", SetupAssistantStep::AccountConfirm, 509, 331},
        {"age_range.ppm", SetupAssistantStep::AgeRange, 480, 382},
        {"filevault.ppm", SetupAssistantStep::FileVault, 566, 401},
        {"filevault_confirm.ppm", SetupAssistantStep::FileVaultConfirm, 510, 306},
        {"welcome.ppm", SetupAssistantStep::Welcome, 480, 481},
        {"normal_app.ppm", SetupAssistantStep::Unknown, 0, 0},
    };
    for (const auto& s : screens) {
        std::ifstream f(fs::path(WSM_TEST_FIXTURE_DIR) / s.file, std::ios::binary);
        std::string magic; int width=0, height=0, max=0;
        f >> magic >> width >> height >> max; f.get();
        CHECK(f && magic == "P6" && width == 160 && height == 90 && max == 255);
        std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 3);
        f.read(reinterpret_cast<char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
        CHECK(static_cast<size_t>(f.gcount()) == pixels.size());
        const auto action = recognize_setup_assistant(pixels.data(), width, height);
        CHECK(action.step == s.step);
        CHECK(action.x == s.x * 32767 / 960 && action.y == s.y * 32767 / 540);
    }
    CHECK(recognize_setup_assistant(nullptr, 0, 0).step == SetupAssistantStep::Unknown);
    std::vector<uint8_t> blank(160 * 90 * 3, 255);
    CHECK(recognize_setup_assistant(blank.data(), 160, 90).step == SetupAssistantStep::Unknown);
    if (const char* full_dir = std::getenv("WSM_SETUP_FULL_FRAME_DIR")) {
        for (const auto& s : screens) {
            std::ifstream f(fs::path(full_dir) / s.file, std::ios::binary);
            std::string magic; int w = 0, h = 0, max = 0;
            f >> magic >> w >> h >> max; f.get();
            CHECK(f && magic == "P6" && w == 960 && h == 540 && max == 255);
            std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 3);
            f.read(reinterpret_cast<char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
            CHECK(static_cast<size_t>(f.gcount()) == pixels.size());
            CHECK(recognize_setup_assistant(pixels.data(), w, h).step == s.step);
        }
    }

    const fs::path root = fs::temp_directory_path() / ("wsm-app-sync-test-" + std::to_string(GetCurrentProcessId()));
    CHECK(!fs::exists(root));
    fs::create_directories(root / "runtime" / "config" / "guest");
    CHECK(!wsm::core::QmpUnixClient((root / "missing-qmp.sock").string()).type_ascii_text("test"));
    const auto ssh_key = root / "runtime" / "config" / "guest" / "id_ed25519";
    CHECK(ssh_private_key_path(root.string()).empty());
    { std::ofstream(ssh_key) << "test key"; }
    CHECK(ssh_private_key_path(root.string()) == ssh_key.string());
    CHECK(restrict_to_current_account(ssh_key));
    char previous_local[MAX_PATH]{};
    const DWORD previous_len = GetEnvironmentVariableA("LOCALAPPDATA", previous_local, MAX_PATH);
    CHECK(previous_len > 0 && previous_len < MAX_PATH);
    CHECK(SetEnvironmentVariableA("LOCALAPPDATA", root.string().c_str()));
    const std::string copy = ssh_private_key_path_impl(root.string(), true);
    CHECK(!copy.empty() && fs::path(copy) != ssh_key && same_key_contents(ssh_key, copy));
    const auto root2 = root / "second-install";
    fs::create_directories(root2 / "runtime" / "config" / "guest");
    const auto key2 = root2 / "runtime" / "config" / "guest" / "id_ed25519";
    { std::ofstream(key2) << "different key"; }
    const std::string copy2 = ssh_private_key_path_impl(root2.string(), true);
    CHECK(!copy2.empty() && copy2 != copy && same_key_contents(key2, copy2));
    CHECK(SetEnvironmentVariableA("LOCALAPPDATA", previous_local));
    fs::remove(fs::path(copy)); fs::remove(fs::path(copy).parent_path());
    fs::remove(fs::path(copy2)); fs::remove(fs::path(copy2).parent_path());
    fs::remove(root / "WSM" / "ssh"); fs::remove(root / "WSM");
    fs::remove(key2); fs::remove(key2.parent_path()); fs::remove(key2.parent_path().parent_path());
    fs::remove(key2.parent_path().parent_path().parent_path()); fs::remove(root2);
    fs::remove(ssh_key);
    CHECK(should_isolate_reims_registry(root));
    const auto vm_dir = root / "runtime" / "reims-ctl" / "vms" / "wsm-default";
    fs::create_directories(vm_dir);
    { std::ofstream(vm_dir / "vm.toml") << "legacy"; }
    CHECK(!should_isolate_reims_registry(root));
    const auto isolated_registry = root / "runtime" / "config" / "reims-ctl";
    fs::create_directories(isolated_registry);
    CHECK(should_isolate_reims_registry(root));
    fs::remove(vm_dir / "vm.toml"); fs::remove(vm_dir); fs::remove(vm_dir.parent_path());
    fs::remove(vm_dir.parent_path().parent_path()); fs::remove(isolated_registry);
    const auto redirected = root / "redirected-desktop";
    fs::create_directories(redirected);
    std::string report_path;
    CHECK(write_diagnostic_report({root / "missing-desktop", redirected}, "report.txt", "setup log content", report_path));
    CHECK(fs::exists(redirected / "report.txt"));
    { std::ifstream in(redirected / "report.txt"); std::string content; std::getline(in, content); CHECK(content == "setup log content"); }
    CHECK(!write_diagnostic_report({root / "missing-desktop"}, "report.txt", "x", report_path));
    const auto programs = root / "start", desktop = root / "desktop";
    fs::create_directories(programs); fs::create_directories(desktop);
    { std::ofstream(programs / "Sketch.lnk") << "existing Windows shortcut";
      std::ofstream(desktop / "Sketch.lnk") << "existing Windows shortcut"; }
    std::string link;
    CHECK(create_app_shortcuts_in("Sketch", "com.example.sketch", "", programs, desktop, link));
    CHECK(fs::exists(programs / "Sketch (macOS).lnk"));
    CHECK(fs::exists(desktop / "Sketch (macOS).lnk"));
    { std::ifstream f(desktop / "Sketch.lnk"); std::string content; std::getline(f, content); CHECK(content == "existing Windows shortcut"); }
    CHECK(create_app_shortcuts_in("Sketch", "com.example.sketch", "", programs, desktop, link));
    CHECK(!fs::exists(desktop / "Sketch (macOS 2).lnk"));
    CHECK(create_app_shortcuts_in("Čarobnjak", "com.example.unicode", "", programs, desktop, link));
    CHECK(fs::exists(desktop / L"Čarobnjak.lnk"));
    const auto db = (root / "apps.json").string();
    AppRegistry apps(db);
    AppBundleInfo app; app.id = "com.example.app"; app.name = "An \"App\" {Example}";
    app.bundle_path = "/Applications/Alice's App.app"; app.executable_path = app.bundle_path;
    apps.upsert(app); CHECK(apps.save());
    AppRegistry reopened(db); CHECK(reopened.load());
    AppBundleInfo found; CHECK(reopened.find(app.id, found));
    CHECK(found.name == app.name && found.bundle_path == app.bundle_path);

    const fs::path password_file = root / "runtime" / "config" / "guest" / "password";
    const fs::path pending_file = root / "runtime" / "config" / "guest" / "password.pending";
    { std::ofstream f(password_file); f << "original123"; }
    std::string error, value;
    CHECK(!change_runtime_password_with_runner(root.string(), "short", error, fake_guest));
    CHECK(!fs::exists(pending_file));
    probe_result = 255; error.clear();
    CHECK(!change_runtime_password_with_runner(root.string(), "new password 123", error, fake_guest));
    CHECK(!fs::exists(pending_file));
    probe_result = 0;
    guest_result = 11; error.clear();
    CHECK(!change_runtime_password_with_runner(root.string(), "new password 123", error, fake_guest));
    CHECK(!fs::exists(pending_file));
    CHECK(read_runtime_password(root.string(), value, error) && value == "original123");
    guest_result = 255; error.clear();
    CHECK(!change_runtime_password_with_runner(root.string(), "new password 123", error, fake_guest));
    CHECK(fs::exists(pending_file));
    CHECK(!read_runtime_password(root.string(), value, error));
    CHECK(captured_script.find("new password 123") == std::string::npos);
    fs::remove(pending_file); // this isolated test simulates resolving an interrupted change
    guest_result = 0; error.clear();
    CHECK(change_runtime_password_with_runner(root.string(), "new password 123", error, fake_guest));
    CHECK(!fs::exists(pending_file));
    CHECK(read_runtime_password(root.string(), value, error) && value == "new password 123");
    fs::remove(programs / "Sketch.lnk"); fs::remove(programs / "Sketch (macOS).lnk");
    fs::remove(desktop / "Sketch.lnk"); fs::remove(desktop / "Sketch (macOS).lnk");
    fs::remove(programs / L"Čarobnjak.lnk"); fs::remove(desktop / L"Čarobnjak.lnk");
    fs::remove(programs); fs::remove(desktop);
    fs::remove(redirected / "report.txt"); fs::remove(redirected);
    fs::remove(password_file); fs::remove(root / "apps.json");
    fs::remove(root / "runtime" / "config" / "guest"); fs::remove(root / "runtime" / "config");
    fs::remove(root / "runtime"); fs::remove(root);
    std::cout << "App paths, registry and password transaction tests passed.\n";
    return 0;
}
