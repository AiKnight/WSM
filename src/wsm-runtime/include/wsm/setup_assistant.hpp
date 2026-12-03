#pragma once
#include <cstdint>

namespace wsm::runtime {
enum class SetupAssistantStep { Unknown, Country, Update, Account, AccountMenu, AccountConfirm, AgeRange, AppleAccount, FileVault, FileVaultConfirm, Welcome, WelcomePending, Analytics };
struct SetupAssistantAction { SetupAssistantStep step = SetupAssistantStep::Unknown; int x = 0, y = 0; };
// Only recognize known setup screens; unknown screens must never cause an automatic click.
SetupAssistantAction recognize_setup_assistant(const uint8_t* rgb, int width, int height);
// Read-only states have no safe button and must never result in a mouse click.
inline bool setup_action_clickable(SetupAssistantStep step) {
    return step != SetupAssistantStep::Unknown && step != SetupAssistantStep::Country && step != SetupAssistantStep::WelcomePending;
}
inline bool welcome_restart_due(bool new_install, bool already_attempted, int stable_seconds) {
    return new_install && !already_attempted && stable_seconds >= 120;
}
}
