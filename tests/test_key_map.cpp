#include "platform/key_map.h"
#include "test_support.h"

#include <linux/input-event-codes.h>

TEST(text_entry_types_fxzc_and_shift) {
    CHECK_EQ(platform::map_shell_key(KEY_F, false, false, true), platform::kNavUp);
    CHECK_EQ(platform::map_shell_key(KEY_X, false, false, true), platform::kNavDown);
    CHECK_EQ(platform::map_shell_key(KEY_Z, false, false, true), platform::kNavLeft);
    CHECK_EQ(platform::map_shell_key(KEY_C, false, false, true), platform::kNavRight);
    CHECK_EQ(platform::map_shell_key(KEY_F, true, false, true), static_cast<uint32_t>('f'));
    CHECK_EQ(platform::map_shell_key(KEY_X, true, false, true), static_cast<uint32_t>('x'));
    CHECK_EQ(platform::map_shell_key(KEY_Z, true, false, true), static_cast<uint32_t>('z'));
    CHECK_EQ(platform::map_shell_key(KEY_C, true, false, true), static_cast<uint32_t>('c'));
    CHECK_EQ(platform::map_shell_key(KEY_F, true, true, true), static_cast<uint32_t>('F'));
}

TEST(matrix_symbols_differ_from_usb) {
    CHECK_EQ(platform::map_shell_key(26, true, false, true), static_cast<uint32_t>('!'));
    CHECK_EQ(platform::map_shell_key(53, true, false, true), static_cast<uint32_t>('('));
    CHECK_EQ(platform::map_shell_key(92, true, false, true), static_cast<uint32_t>('/'));
    CHECK_EQ(platform::map_shell_key(80, true, false, true), static_cast<uint32_t>(':'));
    CHECK_EQ(platform::map_shell_key(94, true, false, true), static_cast<uint32_t>(')'));
    CHECK_EQ(platform::map_shell_key(KEY_SLASH, true, false, false), static_cast<uint32_t>('/'));
    CHECK_EQ(platform::map_shell_key(200, true, false, true), 0u);
}
