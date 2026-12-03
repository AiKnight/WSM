#include "wsm/setup_assistant.hpp"
#include <array>
#include <cstddef>
#include <limits>

namespace wsm::runtime {
namespace {
#include "setup_assistant_templates.inc"
static_assert(sizeof(sample_age_range) == (118 - 42) * (88 - 19) * 3,
              "Age-range reference must contain only the matching region");
struct Sample {
    SetupAssistantStep step;
    int x0, y0, x1, y1;
    const unsigned char* pixels;
    int click_x, click_y;  // reference screenshot coordinates (960 x 540)
};
constexpr Sample samples[] = {
    {SetupAssistantStep::Country,          58,23,102,38, sample_country,           0,0},
    // Choose only downloading, never automatic installation, on this exact update screen.
    {SetupAssistantStep::Update,           58,23,104,46, sample_update,         325,414},
    {SetupAssistantStep::Account,          58,24,100,57,sample_account,           335,401},
    {SetupAssistantStep::AccountMenu,      47,63,68,75, sample_account_menu,      335,429},
    {SetupAssistantStep::AccountConfirm,   67,31,94,60, sample_account_confirm,   509,331},
    // Tahoe age-range screen; Adult is the bottom option in the reference frame.
    {SetupAssistantStep::AgeRange,          42,19,118,88, sample_age_range,          480,382},
    {SetupAssistantStep::FileVault,        58,24,100,52,sample_filevault,         566,401},
    {SetupAssistantStep::FileVaultConfirm, 67,34,94,56, sample_filevault_confirm, 510,306},
    {SetupAssistantStep::Welcome,          55,30,105,84,sample_welcome,           480,481},
};
}

SetupAssistantAction recognize_setup_assistant(const uint8_t* rgb, int width, int height) {
    if (!rgb || width < 160 || height < 90) return {};
    const Sample* best = nullptr;
    double best_error = std::numeric_limits<double>::max();
    for (const auto& sample : samples) {
        size_t n = 0; double error = 0;
        for (int y = sample.y0; y < sample.y1; ++y) {
            const int y0 = y * height / 90, y1 = (y + 1) * height / 90;
            for (int x = sample.x0; x < sample.x1; ++x) {
                const int x0 = x * width / 160, x1 = (x + 1) * width / 160;
                std::array<unsigned int, 3> sum{}; unsigned int count = 0;
                for (int py = y0; py < y1; ++py) for (int px = x0; px < x1; ++px) {
                    const size_t off = (static_cast<size_t>(py) * width + px) * 3;
                    for (int c = 0; c < 3; ++c) sum[c] += rgb[off + c];
                    ++count;
                }
                if (!count) return {};
                for (int c = 0; c < 3; ++c) {
                    const int delta = static_cast<int>(sum[c] / count) - sample.pixels[n++];
                    error += delta < 0 ? -delta : delta;
                }
            }
        }
        error /= static_cast<double>(n);
        if (error < best_error) { best_error = error; best = &sample; }
    }
    // Tight threshold intentionally rejects unfamiliar OS versions, languages and screens.
    if (!best || best_error > 1.5) return {};
    return {best->step, best->click_x * 32767 / 960, best->click_y * 32767 / 540};
}
}
