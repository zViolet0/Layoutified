#include <Geode/Geode.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>

#include <initializer_list>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace geode::prelude;

namespace ly {

    // ---------- settings ----------

    // objects with "No Touch" / "Passable" enabled have no real hitbox,
    // so they get removed like any other hitbox-less object.
    // set either to false to keep them
    constexpr bool kRemoveNoTouch  = true;
    constexpr bool kRemovePassable = true;

    struct Stats {
        size_t kept = 0;
        size_t removed = 0;
        std::map<int, size_t> removedIds; // id -> count (debug log)
        std::map<int, size_t> keptIds;    // id -> count (debug log)
    };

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

    static std::string channel(int r, int g, int b, int id) {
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

    // ---------- object ID tables ----------
    // built from the community object ID table
    // (https://flowvix.github.io/gd-info-explorer/ids)
    //
    // if a decoration survives, find its ID in the debug log (or the editor)
    // and add it to the right section below.
    // if something that should stay gets removed, add it to alwaysKeepIds().

    static std::unordered_set<int> const& removedIds() {
        static std::unordered_set<int> const ids = [] {
            std::unordered_set<int> s;
            auto add = [&](std::initializer_list<int> list) { s.insert(list); };
            auto range = [&](int a, int b) { for (int i = a; i <= b; i++) s.insert(i); };

            // ===== visual triggers =====

            // color triggers (bg, ground, line, obj, 3dl, color 1-4, generic)
            add({ 29, 30, 104, 105, 221, 717, 718, 743, 744, 899, 900, 915 });
            // pulse, alpha (alpha is what hides objects, removing it makes everything visible)
            add({ 1006, 1007 });
            // bg effect on/off, edit mg, change bg/ground/mg, bg speed, mg speed
            add({ 1818, 1819, 2999, 3029, 3030, 3031, 3606, 3612 });
            // old enter effect triggers (+ the "no enter effect" trigger)
            range(22, 28);
            range(55, 59);
            add({ 1915 });
            // shake, animate, gradient
            add({ 1520, 1585, 2903 });
            // shader setup + all shaders
            add({ 2904, 2905, 2907 });
            range(2909, 2917);
            range(2919, 2924);
            // area move/rotate/scale/fade/tint, edit area, enter, enter stop, area stop
            range(3006, 3015);
            range(3017, 3021);
            add({ 3023, 3024 });
            // custom particle object + spawn particle trigger
            add({ 2065, 3608 });

            // ===== glow =====

            range(503, 505);                 // medium glow
            range(1009, 1013);               // small/large glow corners + straight
            range(1269, 1274);               // slope corner glow
            range(1291, 1293);               // half medium/small/large glow
            range(1758, 1763);               // slope glow
            add({ 1753, 1754, 1757 });       // thin lines (+glow)
            range(1886, 1888);               // glow orbs (the "glow spheres")

            // ===== decoration blocks / slopes (named "Decorative") =====

            add({ 502 });
            range(681, 708);
            range(1820, 1828);
            range(1893, 1902);
            add({ 273 });                    // non-solid colored bricks
            add({ 1798 });                   // decorative slope outline

            // ===== 3DL pieces =====

            range(506, 640);
            add({ 902 });
            range(943, 951);
            range(980, 988);
            range(1024, 1032);
            range(1063, 1071);
            range(1529, 1540);
            range(1552, 1560);

            // NOTE: outline blocks/slopes (outline, thick outline, neon outline,
            // grass outline, shiny outline, ...) have hitboxes, so they are kept.

            // ===== fill blocks / fillers =====

            range(1099, 1118);               // industrial block fillers
            range(1352, 1355);
            range(1387, 1394);
            range(1442, 1452);
            range(1513, 1515);
            add({ 1781, 1782, 1783, 1784 });
            add({ 1789, 1790, 1791, 1792 });
            add({ 1799, 1800, 1801, 1802, 1805, 1806, 1809, 1810 });
            add({ 73, 193, 873, 878, 889, 896, 917, 1365, 1440, 1623, 1673, 1771, 1776, 1878 }); 
            add({ 297, 476, 829, 847, 874, 877, 882, 895, 1086, 1161, 1199, 1309, 1362, 1364, 1383, 1458, 1512, 1624, 1630, 1636, 1650, 1656, 1661, 1664, 1665, 1666, 1667, 1669, 1670, 1671, 1672, 1677, 1684, 1773, 1795, 1807, 1862, 1865, 1866, 1868, 1873, 1874, 1875, 1877 });    // objects that i took from grief
            add({ 473, 807, 826, 843, 848, 869, 880, 885, 888, 890, 891, 1045, 1087, 1088, 1090, 1160, 1198, 1200, 1201, 1225, 1316, 1320, 1356, 1363, 1395, 1435, 1438, 1459, 1627, 1629, 1632, 1638, 1642, 1645, 1648, 1649, 1651, 1663, 1680, 1785, 1869, 1870, 1871, 1872, 1883 }); // more objects from grief
            add({ 32, 33, 474, 656, 723, 735, 816, 827, 867, 872, 884, 1092, 1158, 1191, 1205, 1310, 1317, 1370, 1386, 1432, 1433, 1436, 1439, 1441, 1461, 1463, 1510, 1511, 1612, 1613, 1621, 1625, 1626, 1628, 1631, 1635, 1637, 1647, 1652, 1668, 1804, 1808, 1908, 1909 });         // even more objects from grief
            add({ 841, 990, 1091, 1299, 1367, 1654, 1657, 1658 });
            range(3038, 3049);               // spike fillers / outlines

            // ===== overlays, shading, details =====

            range(2708, 2807);               // bubbly liquid block edges
            range(2927, 2942);
            range(2852, 2863);               // small shaded block shading/outlines
            range(2961, 2972);               // shiny block overlays
            range(2987, 2998);               // grass overlays
            add({ 1046, 1048 });             // textured grass base detail
            add({ 1471, 1472, 1473, 1496, 1507, 1617 }); // grass toppers, rock piles
            add({ 2895, 2896, 2897 });       // smart templates

            // ===== chains, rods, pipes =====

            add({ 41, 106, 107, 110, 498, 499 });         // chains
            add({ 15, 16, 17, 134, 151, 152, 153, 190 }); // rods
            add({ 225, 226 });
            range(229, 232);
            range(237, 241);
            range(283, 285);
            add({ 500, 501 });
            range(668, 672);
            range(850, 863);
            add({ 893, 894 });
            range(1001, 1005);
            add({ 1120 });
            range(1122, 1127);
            range(1132, 1139);
            range(1241, 1259);
            range(1277, 1290);
            range(1737, 1741);
            range(3050, 3091);               // thin shaded chains/pipes, small outlined shapes, crystals
            range(409, 413);                 // mechanical connectors
            range(453, 457);
            add({ 1756, 448 });

            // ===== clouds, grass, bushes, water =====

            add({ 48, 49, 129, 130, 131, 222, 223, 224, 936, 937, 938 }); // clouds
            add({ 406, 407, 408, 414, 906, 940, 941, 942, 939 });         // patches of grass, flower
            range(907, 910);                 // bushes
            range(1919, 1921);               // blobby bushes
            add({ 419, 420, 472 });               // water

            // ===== gears, wheels, spinning / pulsing decoration (cogs etc.) =====

            add({ 85, 86, 87, 97 });         // decorative gears
            range(137, 139);                 // wheels
            range(375, 378);                 // rotating arms
            range(394, 396);                 // rotating hexagons
            range(1019, 1021);               // rotating shine
            range(1521, 1528);               // jointless arms, rotating particles
            range(1830, 1838);               // quarter circles
            range(997, 1000);                // split circles
            range(1055, 1061);               // rotating rings, swirls
            add({ 1752 });
            range(50, 54);                   // pulsing shapes
            add({ 60, 132, 133, 136, 148, 149, 150, 236, 405, 460 });
            range(494, 497);
            add({ 925, 926 });               // rainbow arcs
            range(1764, 1768);               // tiny shapes
            range(450, 452);                 // equalizers

            // ===== blocks confirmed as no-hitbox by testing =====

            // from the "Copy IDs" lists of test levels made only of decoration
            add({
                5, 80, 120, 279, 280, 281, 282, 449, 719, 721, 738, 756, 758,
                811, 814, 817, 842, 868, 883, 916, 957, 992, 1047, 1084, 1089,
                1166, 1169, 1172, 1181, 1311, 1314, 1315, 1318, 1349, 1368,
                1431, 1464, 1622, 1634, 1641, 1643, 1646, 1655, 1679, 1742,
                1770, 1774, 1775, 1794, 1867, 1876, 1881, 1882, 2974, 2977,
            });
            add({
                154, 155, 156, 180, 181, 182,
                211, 259, 266, 477, 478, 479, 480, 481, 482,
                485, 486, 487, 488, 489, 490, 491,
                641, 642, 643, 644, 645, 646, 647, 648, 649, 650,
                658, 659, 722, 734, 739, 752, 753, 754, 755, 759,
                903, 904, 905, 1075, 1076, 1077,
                1140, 1141, 1142, 1143, 1144, 1145, 1146, 1147, 1148, 1149,
                1150, 1151, 1153, 1298,
            });

            range(1685, 1696);               // puzzle pieces
            range(927, 935);                 // rainbow blocks

            // ===== misc decoration =====

            range(18, 21);                   // decorative spikes
            range(113, 115);                 // decorative bricks
            range(123, 128);                 // decorative thorns
            range(157, 159);                 // wavy decoration
            add({ 191, 198, 199, 393 });     // fake black spikes
            range(1889, 1892);               // fake spikes
            add({ 227, 228, 242, 767 });     // highlights
            range(233, 235);                 // decorative light bricks
            add({ 245, 246, 277, 278 });
            add({ 914, 1615 });              // text, counter label
            add({ 1596, 1597 });             // skull decoration
            range(1600, 1610);               // signs, cartoon shapes
            add({ 1843 });                   // wood plank
            range(1844, 1848);               // cartoon hands
            range(3621, 3639);               // circle/heart/star/arrow/etc shapes
            add({ 3642 });                   // bpm guide
            range(3646, 3654);               // icons
            range(3656, 3659);               // triangle particles
            range(3801, 3999);               // particle sprites, icons, difficulty faces

            // ===== animations =====

            add({ 920, 921, 923, 924 });     // fire
            range(1050, 1054);
            range(1516, 1519);               // waterfalls, sparkle
            add({ 1586, 1700 });             // particle squares / circles
            range(1591, 1593);               // lava
            add({ 1618 });
            range(1697, 1699);               // glowing electricity
            range(1839, 1842);
            range(1849, 1858);
            add({ 1860 });
            range(1936, 1939);
            range(2020, 2055);
            add({ 2864, 2865 });
            range(2867, 2895);
            range(3000, 3002);

            // ===== pixel art =====

            range(2070, 2700);
            range(3092, 3097);
            range(3101, 3599);
            range(3700, 3799);
            range(4000, 4385);
            range(4401, 4539);               // pixel collectables

            return s;
        }();
        return ids;
    }

    // never removed, even if the game would class them as decoration
    // (the layout still needs these to play correctly)
    static std::unordered_set<int> const& alwaysKeepIds() {
        static std::unordered_set<int> const ids = {
            31,   // start pos
            678, 679, 680, // saws (colored gears)
            1816, // collision block
            3032, // keyframe point
            3640, // collision state block
            3643, // player touch toggle block
        };
        return ids;
    }

    static bool shouldRemoveId(int id) {
        static std::unordered_map<int, bool> cache;

        if (auto it = cache.find(id); it != cache.end()) return it->second;

        bool remove = false;

        if (alwaysKeepIds().contains(id)) {
            remove = false;
        }
        else if (removedIds().contains(id)) {
            remove = true;
        }
        else if (auto obj = GameObject::createWithKey(id)) {
            // fallback for IDs that aren't in the table
            if (obj->m_objectType == GameObjectType::Decoration) remove = true;
        }

        cache[id] = remove;
        return remove;
    }

    // ---------- object rewriting ----------

    // keys that get stripped from the objects that stay
    static bool isStrippedKey(std::string const& k) {
        return k == "19" ||                  // legacy (1.9) color
               k == "21" || k == "22" ||     // main / detail color channel
               k == "41" || k == "42" ||     // HSV enabled
               k == "43" || k == "44" ||     // HSV values
               k == "135";                   // "Hide" (extra tab), makes the object visible
    }

    // returns "" if the object was removed
    static std::string rewriteObject(std::string const& objStr, Stats& stats) {
        auto parts = split(objStr, ',');

        std::vector<std::string> out;
        out.reserve(parts.size());

        int id = 0;
        bool remove = false;
        bool noHitbox = false;

        for (size_t i = 0; i + 1 < parts.size(); i += 2) {
            auto const& key = parts[i];
            auto const& val = parts[i + 1];

            if (key == "1") {
                id = numFromString<int>(val).unwrapOr(0);
                if (shouldRemoveId(id)) {
                    remove = true;
                    break;
                }
            }

            if (kRemoveNoTouch  && key == "121" && val == "1") noHitbox = true;
            if (kRemovePassable && key == "134" && val == "1") noHitbox = true;

            if (isStrippedKey(key)) continue;

            out.push_back(key);
            out.push_back(val);
        }

        if (id == 0) remove = true; // malformed
        if (noHitbox && !alwaysKeepIds().contains(id)) remove = true;

        if (remove) {
            stats.removed++;
            stats.removedIds[id]++;
            return "";
        }

        stats.kept++;
        stats.keptIds[id]++;
        return join(out, ',');
    }

    static std::string makeLayoutString(std::string const& raw, Stats& stats) {
        auto segments = split(raw, ';');
        if (segments.empty()) return raw;

        std::string result = rewriteHeader(segments[0]) + ";";

        for (size_t i = 1; i < segments.size(); i++) {
            if (segments[i].empty()) continue;
            auto obj = rewriteObject(segments[i], stats);
            if (!obj.empty()) result += obj + ";";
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

        Stats stats;
        std::string layout = makeLayoutString(decompressed, stats);

        log::info("Layoutified: kept {} objects, removed {}", stats.kept, stats.removed);
        for (auto const& [id, count] : stats.keptIds) {
            log::debug("Layoutified: kept object {} x{}", id, count);
        }
        for (auto const& [id, count] : stats.removedIds) {
            log::debug("Layoutified: removed object {} x{}", id, count);
        }

        auto level = GJGameLevel::create();
        level->m_levelName = fmt::format("{} Layout", std::string(original->m_levelName));
        level->m_levelDesc = ZipUtils::base64URLEncode(fmt::format("The layout version of the level {}. Generated by Layoutified", std::string(original->m_levelName)));
        level->m_levelType = GJLevelType::Editor;
        level->m_isEditable = true;
        level->m_levelID = 0;
        level->m_songID = original->m_songID;
        level->m_audioTrack = original->m_audioTrack;
        level->m_gameVersion = original->m_gameVersion;
        level->m_levelString = ZipUtils::compressString(layout, false, -1, 0);

        LocalLevelManager::get()->m_localLevels->insertObject(level, 0);

        auto message = fmt::format(
            "Layout created!\nKept <cg>{}</c> objects, removed <cr>{}</c>.\nYou'll find it in <cy>My Levels</c>.",
            stats.kept, stats.removed
        );

        if (!Mod::get()->getSettingValue<bool>("debug-mode")) {
            FLAlertLayer::create("Layoutified", message, "OK")->show();
            return;
        }

        // debug mode: lists of every kept / removed ID (id x count)
        auto toList = [](std::map<int, size_t> const& m) {
            std::string out;
            for (auto const& [id, count] : m) {
                if (!out.empty()) out += ", ";
                out += fmt::format("{}x{}", id, count);
            }
            return out;
        };
        std::string idReport = fmt::format(
            "Kept: {}\nRemoved: {}", toList(stats.keptIds), toList(stats.removedIds)
        );

        createQuickPopup(
            "Layoutified",
            message,
            "OK", "Copy IDs",
            [idReport](FLAlertLayer*, bool copy) {
                if (!copy) return;
                clipboard::write(idReport);
                Notification::create("Copied kept and removed IDs", NotificationIcon::Success)->show();
            }
        );
    }
}

// ---------- the button ----------

class $modify(LyLevelInfoLayer, LevelInfoLayer) {
    struct Fields {
        CCMenuItemSpriteExtra* m_lyBtn = nullptr;
    };

    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;

        // use the logo as the button, fall back to the old "Ly" circle if it didn't load
        CCNode* spr = nullptr;
        if (auto logo = CCSprite::create("button-logo.png"_spr)) {
            if (logo->getTexture()) {
                limitNodeSize(logo, { 38.f, 38.f }, 1.f, 0.1f);
                spr = logo;
            }
        }
        if (!spr) {
            auto label = CCLabelBMFont::create("Ly", "bigFont.fnt");
            spr = CircleButtonSprite::create(label);
        }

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