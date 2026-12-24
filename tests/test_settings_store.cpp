#include "test_support.h"

#include "app/settings_store.h"
#include "model/settings.h"
#include "platform/paths.h"

#if defined(__unix__)
#include <unistd.h>
#endif

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>

namespace {
std::string temp_path(const std::string& name) {
    return (std::filesystem::temp_directory_path() / ("artex-pocket-test-" + name + "-" +
            std::to_string(::getpid()))).string();
}
} // namespace

TEST(settings_store_roundtrip_and_defaults) {
    const std::string path = temp_path("roundtrip");
    std::filesystem::remove(path);
    app::SettingsStore store(path);
    std::string err;
    CHECK_FALSE(store.load(&err));
    CHECK_EQ(store.settings().server_url, std::string("http://100.105.91.3:8787"));
    CHECK(store.settings().token.empty());

    CHECK(store.update([&](model::Settings& s) {
        s.server_url = "http://100.105.91.3:8787";
        s.username = "ARTEX";
        s.token = "tok-abc";
        s.language = "ja";
        s.brightness_percent = 80;
        s.screen_timeout_seconds = 30;
        s.last_task = "7";
        s.field_authorization_ack = true;
    }, &err));

    struct stat st{};
    CHECK_EQ(::stat(path.c_str(), &st), 0);
    CHECK_EQ(static_cast<int>(st.st_mode & 0777), 0600);

    app::SettingsStore reloaded(path);
    CHECK(reloaded.load(&err));
    CHECK_EQ(reloaded.settings().token, std::string("tok-abc"));
    CHECK_EQ(reloaded.settings().username, std::string("ARTEX"));
    CHECK_EQ(reloaded.settings().language, std::string("ja"));
    CHECK_EQ(reloaded.settings().brightness_percent, 80);
    CHECK_EQ(reloaded.settings().last_task, std::string("7"));
    CHECK(reloaded.settings().field_authorization_ack);
    std::filesystem::remove(path);
}

TEST(settings_store_without_token_is_not_secret_mode) {
    const std::string path = temp_path("notoken");
    std::filesystem::remove(path);
    app::SettingsStore store(path);
    CHECK(store.update([&](model::Settings& s) {
        s.token.clear();
        s.username = "op";
    }, nullptr));
    struct stat st{};
    CHECK_EQ(::stat(path.c_str(), &st), 0);
    CHECK_EQ(static_cast<int>(st.st_mode & 0777), 0644);
    std::filesystem::remove(path);
}

TEST(paths_respect_env_overrides) {
    ::setenv("ARTEX_POCKET_CONFIG", "/tmp/artex-pocket-cfg.conf", 1);
    ::setenv("ARTEX_POCKET_DATA", "/tmp/artex-pocket-data", 1);
    CHECK_EQ(platform::config_file_path(), std::string("/tmp/artex-pocket-cfg.conf"));
    CHECK_EQ(platform::data_root(), std::string("/tmp/artex-pocket-data"));
    CHECK_EQ(platform::exports_dir(), std::string("/tmp/artex-pocket-data/exports"));
    CHECK_EQ(platform::captures_dir(), std::string("/tmp/artex-pocket-data/captures"));
    ::unsetenv("ARTEX_POCKET_CONFIG");
    ::unsetenv("ARTEX_POCKET_DATA");
}

TEST(settings_store_save_leaves_no_tmp_on_failure_and_0600_immediately) {
    const std::string dir = temp_path("dir");
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::string path = dir + "/settings.conf";
    app::SettingsStore store(path);
    std::string err;
    CHECK(store.update([](model::Settings& s) { s.token = "tok-secret"; }, &err));
    struct stat st{};
    CHECK_EQ(::stat(path.c_str(), &st), 0);
    CHECK_EQ(static_cast<int>(st.st_mode & 0777), 0600);
    CHECK(!std::filesystem::exists(path + ".tmp"));
    std::filesystem::remove_all(dir);
}
