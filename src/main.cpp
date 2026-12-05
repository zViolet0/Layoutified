#include <Geode/Geode.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>

#include <unordered_map>
#include <unordered_set>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace ly {

    // ---------- small helpers ----------

    static std::vector<std::string> split(std::string const& s, char delim) {
        std::vector<std::string> out;
        size_t start = 0;
        while (true) {
            size_t pos = s.find(delim, start);
            if (pos == std::string::npos) {
                out.push_back(s.substr(start));
                break;
            }
            out.push_back(s.substr(start, pos - start));
            start = pos + 1;
        }
        return out;
    }

    static std::string join(std::vector<std::string> const& v, char delim) {
        std::string out;
        for (size_t i = 0; i < v.size(); i++) {
            if (i) out += delim;
            out += v[i];
        }
        return out;
    }

    // ---------- default colors / header ----------

    static std::string channel(int r, int g, int b, int id, bool copyOpacityFix = false) {
        return fmt::format(
            "1_{}_2_{}_3_{}_11_255_12_255_13_255_4_-1_6_{}_7_1_15_1_18_0_8_1",
            r, g, b, id
        );
    }

    static std::string defaultChannels() {
        std::vector<std::string> ch = {
            channel(40, 125, 255, 1000),  // background
            channel(0, 102, 255, 1001),   // ground
            channel(255, 255, 255, 1002), // line
            channel(255, 255, 255, 1003), // 3DL
            channel(255, 255, 255, 1004), // object
            channel(0, 102, 255, 1009),   // ground 2
        };
        return join(ch, '|') + "|";
    }

    static std::string rewriteHeader(std::string const& header) {
        auto parts = split(header, ',');
        std::vector<std::string> out;

        for (size_t i = 0; i + 1 < parts.size(); i += 2) {
            auto const& key = parts[i];
            auto const& val = parts[i + 1];

            // background / ground IDs (re-added below)
            if (key == "kA6" || key == "kA7") continue;
            // legacy color keys + the color channel list (re-added below)
            if (key == "kS29" || key == "kS30" || key == "kS31" || key == "kS32" ||
                key == "kS33" || key == "kS34" || key == "kS35" || key == "kS36" ||
                key == "kS37" || key == "kS38") continue;

            out.push_back(key);
            out.push_back(val);
        }

        out.push_back("kA6"); out.push_back("1");
        out.push_back("kA7"); out.push_back("1");
        out.push_back("kS38"); out.push_back(defaultChannels());

        return join(out, ',');
    }

    // ---------- object filtering ----------

    // purely visual triggers, they have no hitbox and no gameplay effect
    static bool isVisualTrigger(int id) {
        static std::unordered_set<int> const ids = {
            29, 30, 104, 105, 221, 717, 718, 743, 899, // color triggers
            1006,                                      // pulse
            1818, 1819,                                // bg/ground effects
        };
        return ids.contains(id);
    }

    // true if the object should stay in the layout
    static bool shouldKeep(int id) {
        static std::unordered_map<int, bool> cache;

        if (auto it = cache.find(id); it != cache.end()) return it->second;

        bool keep = false;

        if (id == 31) { // start pos
            keep = true;
        }
        else if (isVisualTrigger(id)) {
            keep = false;
        }
        else if (auto obj = GameObject::createWithKey(id)) {
            // gameplay triggers (move, toggle, etc.) stay,
            // anything else without a hitbox is a decoration
            if (obj->m_isTrigger) keep = true;
            else keep = obj->m_objectType != GameObjectType::Decoration;
        }

        cache[id] = keep;
        return keep;
    }

    // strips color channel / HSV data so objects use default colors
    static std::string rewriteObject(std::string const& objStr, bool& keep) {
        auto parts = split(objStr, ',');
        keep = false;

        std::vector<std::string> out;
        for (size_t i = 0; i + 1 < parts.size(); i += 2) {
            auto const& key = parts[i];
            auto const& val = parts[i + 1];

            if (key == "1") {
                auto id = numFromString<int>(val).unwrapOr(0);
                keep = shouldKeep(id);
                if (!keep) return "";
            }

            // 21/22 = main/detail color channel, 41-44 = HSV data
            if (key == "21" || key == "22" ||
                key == "41" || key == "42" ||
                key == "43" || key == "44") continue;

            out.push_back(key);
            out.push_back(val);
        }
        return join(out, ',');
    }

    static std::string makeLayoutString(std::string const& raw) {
        auto segments = split(raw, ';');
        if (segments.empty()) return raw;

        std::string result = rewriteHeader(segments[0]) + ";";

        for (size_t i = 1; i < segments.size(); i++) {
            if (segments[i].empty()) continue;
            bool keep = false;
            auto obj = rewriteObject(segments[i], keep);
            if (keep && !obj.empty()) result += obj + ";";
        }
        return result;
    }

    static void createLayout(GJGameLevel* original) {
        std::string raw = original->m_levelString;
        if (raw.empty()) {
            FLAlertLayer::create("Layoutified", "Level data isn't loaded.", "OK")->show();
            return;
        }

        std::string decompressed = ZipUtils::decompressString(raw, false, 0);
        if (decompressed.empty()) {
            FLAlertLayer::create("Layoutified", "Failed to read the level data.", "OK")->show();
            return;
        }

        std::string layout = makeLayoutString(decompressed);

        auto level = GJGameLevel::create();
        level->m_levelName = fmt::format("{} (Layout)", std::string(original->m_levelName));
        level->m_levelDesc = original->m_levelDesc;
        level->m_levelType = GJLevelType::Editor;
        level->m_isEditable = true;
        level->m_levelID = 0;
        level->m_songID = original->m_songID;
        level->m_audioTrack = original->m_audioTrack;
        level->m_gameVersion = original->m_gameVersion;
        level->m_levelString = ZipUtils::compressString(layout, false, -1, 0);

        LocalLevelManager::get()->m_localLevels->insertObject(level, 0);

        FLAlertLayer::create(
            "Layoutified",
            "Layout created! You'll find it in <cy>My Levels</c>.",
            "OK"
        )->show();
    }
}

// ---------- the button ----------

class $modify(LyLevelInfoLayer, LevelInfoLayer) {
    struct Fields {
        CCMenuItemSpriteExtra* m_lyBtn = nullptr;
    };

    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;

        auto label = CCLabelBMFont::create("Ly", "bigFont.fnt");
        auto spr = CircleButtonSprite::create(label);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(LyLevelInfoLayer::onLayoutify));
        btn->setID("layoutify-button"_spr);
        m_fields->m_lyBtn = btn;

        if (auto menu = this->getChildByID("left-side-menu")) {
            menu->addChild(btn);
            menu->updateLayout();
        }

        // enabled only once the level string is available
        this->updateLyButton(!std::string(level->m_levelString).empty());
        return true;
    }

    void levelDownloadFinished(GJGameLevel* level) {
        LevelInfoLayer::levelDownloadFinished(level);
        this->updateLyButton(!std::string(level->m_levelString).empty());
    }

    void updateLyButton(bool enabled) {
        auto btn = m_fields->m_lyBtn;
        if (!btn) return;
        btn->setEnabled(enabled);
        if (auto img = btn->getNormalImage()) {
            if (auto rgba = typeinfo_cast<CCNodeRGBA*>(img)) {
                rgba->setCascadeColorEnabled(true);
                rgba->setColor(enabled ? ccColor3B{255, 255, 255} : ccColor3B{90, 90, 90});
            }
        }
    }

    void onLayoutify(CCObject*) {
        if (std::string(m_level->m_levelString).empty()) {
            FLAlertLayer::create("Layoutified", "Wait for the level to finish loading first.", "OK")->show();
            return;
        }

        Ref<GJGameLevel> level = m_level;
        createQuickPopup(
            "Layoutified",
            "Create a layout?",
            "No", "Yes",
            [level](FLAlertLayer*, bool yes) {
                if (yes) ly::createLayout(level);
            }
        );
    }
};
