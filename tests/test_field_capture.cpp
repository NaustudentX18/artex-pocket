// SPDX-License-Identifier: AGPL-3.0-only
#include "test_support.h"

#include "model/field_capture.h"
#include "platform/capture_store.h"
#include "platform/process_runner.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

namespace {

std::string make_temp_dir() {
    std::string pattern = "/tmp/artex-pocket-test-XXXXXX";
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    if (::mkdtemp(buffer.data()) == nullptr) {
        return {};
    }
    return std::string(buffer.data());
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

model::CaptureFile entry(const std::string& id, const std::string& path, long long created,
                         bool synced) {
    model::CaptureFile file;
    file.id = id;
    file.category = "wifi";
    file.kind = "packet_capture";
    file.path = path;
    file.bytes = 4;
    file.created_unix = created;
    file.synced = synced;
    return file;
}

} // namespace

TEST(csv_escape_quotes_only_when_needed) {
    CHECK_EQ(model::csv_escape("plain"), std::string("plain"));
    CHECK_EQ(model::csv_escape(""), std::string(""));
    CHECK_EQ(model::csv_escape("a,b"), std::string("\"a,b\""));
    CHECK_EQ(model::csv_escape("say \"hi\""), std::string("\"say \"\"hi\"\"\""));
    CHECK_EQ(model::csv_escape("line\nbreak"), std::string("\"line\nbreak\""));
    CHECK_EQ(model::csv_escape("cr\rhere"), std::string("\"cr\rhere\""));
}

TEST(make_capture_id_is_stable_and_path_safe) {
    CHECK_EQ(model::make_capture_id("wifi", "packet_capture", 1700000000, 4242),
             std::string("wifi-packet_capture-1700000000-4242"));
    CHECK_EQ(model::make_capture_id("../etc", "weird kind", 1, 2),
             std::string(".._etc-weird_kind-1-2"));
}

TEST(capture_store_writes_csv_and_lists_newest_first) {
    const std::string root = make_temp_dir();
    CHECK(!root.empty());
    platform::CaptureStore store(root);

    std::string error;
    const std::string first = store.new_capture_path("wifi", "scan", "csv", &error);
    CHECK(!first.empty());
    CHECK_EQ(error, std::string(""));
    CHECK(first.find("/wifi/") != std::string::npos);
    CHECK(first.size() > 4 && first.compare(first.size() - 4, 4, ".csv") == 0);

    const bool written = store.write_csv(first, {"ssid", "note"},
                                         {{"Guest, \"Free\"", "line\nbreak"}, {"plain", "ok"}}, &error);
    CHECK(written);
    CHECK_EQ(read_file(first),
             std::string("ssid,note\n\"Guest, \"\"Free\"\"\",\"line\nbreak\"\nplain,ok\n"));

    const std::string second = store.new_capture_path("wifi", "scan", "csv", &error);
    CHECK(!second.empty());
    CHECK(second != first);

    CHECK(store.append_manifest(entry("old", first, 100, false), &error));
    CHECK(store.append_manifest(entry("new", second, 200, false), &error));

    const std::vector<model::CaptureFile> files = store.list(&error);
    CHECK_EQ(files.size(), static_cast<std::size_t>(2));
    if (files.size() == 2) {
        CHECK_EQ(files[0].id, std::string("new"));
        CHECK_EQ(files[1].id, std::string("old"));
        CHECK_EQ(files[1].path, first);
        CHECK_EQ(files[1].bytes, 4LL);
        CHECK_EQ(files[1].created_unix, 100LL);
        CHECK(!files[1].synced);
    }

    std::filesystem::remove_all(root);
}

TEST(capture_store_rejects_unsafe_names) {
    const std::string root = make_temp_dir();
    CHECK(!root.empty());
    platform::CaptureStore store(root);

    std::string error;
    CHECK(store.new_capture_path("../etc", "scan", "csv", &error).empty());
    CHECK(!error.empty());
    error.clear();
    CHECK(store.new_capture_path("wifi", "scan", "../sh", &error).empty());
    CHECK(!error.empty());
    error.clear();
    CHECK(store.new_capture_path("", "scan", "csv", &error).empty());
    CHECK(!error.empty());

    std::filesystem::remove_all(root);
}

TEST(capture_store_update_synced_and_remove) {
    const std::string root = make_temp_dir();
    CHECK(!root.empty());
    platform::CaptureStore store(root);

    std::string error;
    const std::string path = store.new_capture_path("wifi", "packet_capture", "pcap", &error);
    CHECK(!path.empty());
    CHECK(store.write_text(path, "pcap-bytes", &error));
    CHECK(store.append_manifest(entry("capture-1", path, 500, false), &error));

    CHECK(!store.remove_file("capture-1", false, &error));
    CHECK(error.find("not synced") != std::string::npos);
    CHECK(std::filesystem::exists(path));

    CHECK(store.update_synced("capture-1", true, "42", &error));
    const std::vector<model::CaptureFile> files = store.list(&error);
    CHECK_EQ(files.size(), static_cast<std::size_t>(1));
    if (files.size() == 1) {
        CHECK(files[0].synced);
        CHECK_EQ(files[0].task_id, std::string("42"));
    }

    CHECK(!store.update_synced("missing", true, "42", &error));
    CHECK(!error.empty());

    CHECK(store.remove_file("capture-1", false, &error));
    CHECK(!std::filesystem::exists(path));
    CHECK(store.list(&error).empty());

    std::filesystem::remove_all(root);
}

TEST(capture_store_prune_skips_unsynced_unless_forced) {
    const std::string root = make_temp_dir();
    CHECK(!root.empty());
    platform::CaptureStore store(root);

    std::string error;
    const long long now = 1700000000;
    // Each capture is written before the next path is handed out, so the
    // store sees the earlier files and never repeats a name.
    const std::string synced_old = store.new_capture_path("wifi", "scan", "csv", &error);
    CHECK(!synced_old.empty());
    CHECK(store.write_text(synced_old, "x", &error));
    const std::string unsynced_old = store.new_capture_path("wifi", "scan", "csv", &error);
    CHECK(!unsynced_old.empty());
    CHECK(store.write_text(unsynced_old, "x", &error));
    const std::string fresh = store.new_capture_path("wifi", "scan", "csv", &error);
    CHECK(!fresh.empty());
    CHECK(store.write_text(fresh, "x", &error));
    CHECK(synced_old != unsynced_old);
    CHECK(unsynced_old != fresh);
    CHECK(store.append_manifest(entry("synced-old", synced_old, now - 10 * 86400, true), &error));
    CHECK(store.append_manifest(entry("unsynced-old", unsynced_old, now - 10 * 86400, false), &error));
    CHECK(store.append_manifest(entry("fresh", fresh, now - 86400, false), &error));

    CHECK_EQ(store.prune(7, now, false, &error), 1);
    CHECK(!std::filesystem::exists(synced_old));
    CHECK(std::filesystem::exists(unsynced_old));
    CHECK(std::filesystem::exists(fresh));
    CHECK_EQ(store.list(&error).size(), static_cast<std::size_t>(2));

    CHECK_EQ(store.prune(7, now, true, &error), 1);
    CHECK(!std::filesystem::exists(unsynced_old));
    CHECK(std::filesystem::exists(fresh));
    CHECK_EQ(store.list(&error).size(), static_cast<std::size_t>(1));

    CHECK_EQ(store.prune(-1, now, true, &error), -1);
    CHECK(!error.empty());

    std::filesystem::remove_all(root);
}

TEST(capture_store_free_bytes_reports_capacity) {
    const std::string root = make_temp_dir();
    CHECK(!root.empty());
    platform::CaptureStore store(root);

    CHECK(store.free_bytes(root) > 0);
    CHECK_EQ(store.free_bytes(root + "/does-not-exist"), -1LL);
    CHECK_EQ(platform::CaptureStore::kMinFreeBytes, 32LL * 1024 * 1024);

    std::filesystem::remove_all(root);
}

TEST(process_runner_is_argv_only_and_times_out) {
    const std::string marker = "/tmp/artex-pocket-shell-marker";
    std::filesystem::remove(marker);

    const platform::ProcessResult echoed =
        platform::run_process({"/bin/echo", "a; touch " + marker}, 5000, false);
    CHECK(echoed.started);
    CHECK(!echoed.timed_out);
    CHECK_EQ(echoed.exit_code, 0);
    CHECK(echoed.output.find("a; touch " + marker) != std::string::npos);
    CHECK(!std::filesystem::exists(marker)); // never handed to a shell

    const platform::ProcessResult timed_out = platform::run_process({"/bin/sleep", "5"}, 200, false);
    CHECK(timed_out.started);
    CHECK(timed_out.timed_out);
    CHECK(timed_out.error.find("timed out") != std::string::npos);

    const platform::ProcessResult empty = platform::run_process({}, 1000, false);
    CHECK(!empty.started);
    CHECK(!empty.error.empty());
}

TEST(process_handle_captures_output_and_stops) {
    platform::ProcessHandle finished;
    CHECK(finished.start({"/bin/echo", "streamed"}, false, true));
    CHECK(finished.wait(3000));
    CHECK(!finished.running());
    CHECK(finished.output().find("streamed") != std::string::npos);
    CHECK_EQ(finished.exit_code(), 0);

    platform::ProcessHandle running;
    CHECK(running.start({"/bin/sleep", "30"}, false, false));
    CHECK(running.pid() > 0);
    CHECK(running.running());
    CHECK(!running.start({"/bin/sleep", "30"}, false, false)); // one child at a time
    running.stop();
    CHECK(!running.running());
    running.stop(); // idempotent
}
