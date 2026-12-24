// SPDX-License-Identifier: AGPL-3.0-only
#include "i18n.h"

#include <unordered_map>

namespace app {
namespace {

// Every JA/ZH value below must stay inside the glyph set of the bundled
// lv_font_source_han_sans_sc_14/16_cjk subset (about 1450 glyphs). A character
// outside that subset draws as a .notdef box, so translations are worded with
// the characters the font actually carries.
struct Entry {
    const char* en;
    const char* ja;
    const char* zh;
};

const std::unordered_map<std::string, Entry>& table() {
    static const std::unordered_map<std::string, Entry> t = {
        {"Dashboard", {"Dashboard", u8"ダッシュボード", u8"控制台"}},
        {"Connect", {"Connect", u8"接続", u8"連接"}},
        {"Login / Connect", {"Login / Connect", u8"ログイン / 接続", u8"進入 / 連接"}},
        {"Check health (public)", {"Check health (public)", u8"健康確認", u8"健康確認 (公開)"}},
        {"Tasks", {"Tasks", u8"タスク", u8"任務"}},
        {"Task Detail", {"Task Detail", u8"タスク詳細", u8"任務詳細"}},
        {"New Task", {"New Task", u8"新規タスク", u8"新增任務"}},
        {"Approvals", {"Approvals", u8"認可", u8"許可"}},
        {"Findings", {"Findings", u8"検出結果", u8"發現"}},
        {"Traffic", {"Traffic", u8"トラフィック", u8"流量"}},
        {"Chat", {"Chat", u8"チャット", u8"對話"}},
        {"Report", {"Report", u8"レポート", u8"報告"}},
        {"LLM profiles / pool", {"LLM profiles / pool", u8"LLM 設定 / プール", u8"LLM 配置 / 池"}},
        {"System (skills/MCP/logs)", {"System (skills/MCP/logs)", u8"システム (スキル/MCP/ログ)", u8"系統 (技能/MCP/日誌)"}},
        {"Field mode", {"Field mode", u8"フィールドモード", u8"現場模式"}},
        {"Settings / logout", {"Settings / logout", u8"設定 / ログアウト", u8"設定 / 退出"}},
        {"Settings", {"Settings", u8"設定", u8"設定"}},
        {"Activity", {"Activity", u8"アクティビティ", u8"活動"}},
        {"Logout (clears token)", {"Logout (clears token)", u8"ログアウト（トークン削除）", u8"退出（清除連線資料）"}},
        {"Back", {"Back", u8"戻る", u8"返回"}},
        {"Refresh", {"Refresh", u8"更新", u8"更新"}},
        {"Cancel", {"Cancel", u8"キャンセル", u8"取消"}},
        {"Confirm", {"Confirm", u8"確認", u8"確認"}},
        {"Start", {"Start", u8"開始", u8"開始"}},
        {"Stop", {"Stop", u8"停止", u8"停止"}},
        {"Save", {"Save", u8"保存", u8"保存"}},
        {"Field authorization ack", {"Field authorization ack", u8"フィールド認可", u8"現場許可確認"}},
        {"Sync captures", {"Sync captures", u8"キャプチャ同期", u8"同步捕獲"}},
        {"Work", {"Work", u8"作業", u8"工作"}},
        {"Tools", {"Tools", u8"ツール", u8"工具"}},
        {"Safety", {"Safety", u8"安全", u8"安全"}},
        {"Pending", {"Pending", u8"保留", u8"待定"}},
        {"History", {"History", u8"過去", u8"歷史"}},
        {"Rules", {"Rules", u8"ルール", u8"規則"}},
        {"No probe requests yet", {"No probe requests yet", u8"プローブ要求はまだありません", u8"尚無探查請求"}},
        {"Traffic capture is off", {"Traffic capture is off", u8"トラフィックキャプチャは停止中", u8"流量捕獲已關閉"}},
        {"goal must be at least 80 characters", {"goal must be at least 80 characters", u8"目標は80文字以上である必要があります", u8"目標至少需要80個字符"}},
        {"agent busy", {"agent busy", u8"エージェントがビジー", u8"代理正忙"}},
        {"agent busy - message not delivered", {"agent busy - message not delivered", u8"エージェントがビジー - メッセージは配信されませんでした", u8"代理正忙 - 消息未送達"}},
    };
    return t;
}

} // namespace

std::string tr(const std::string& language, const std::string& key) {
    const auto& t = table();
    const auto it = t.find(key);
    if (it == t.end()) {
        return key;
    }
    if (language == "ja") {
        return it->second.ja;
    }
    if (language == "zh") {
        return it->second.zh;
    }
    return it->second.en;
}

bool is_cjk_language(const std::string& language) {
    return language == "ja" || language == "zh";
}

std::string next_language(const std::string& language) {
    if (language == "en") {
        return "ja";
    }
    if (language == "ja") {
        return "zh";
    }
    return "en";
}

} // namespace app
