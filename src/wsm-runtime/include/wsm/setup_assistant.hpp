#pragma once
#include <cstdint>

namespace wsm::runtime {
enum class SetupAssistantStep { Unknown, Country, Update, Account, AccountMenu, AccountConfirm, AgeRange, FileVault, FileVaultConfirm, Welcome };
struct SetupAssistantAction { SetupAssistantStep step = SetupAssistantStep::Unknown; int x = 0, y = 0; };
// Only recognize known setup screens; unknown screens must never cause an automatic click.
SetupAssistantAction recognize_setup_assistant(const uint8_t* rgb, int width, int height);
}
