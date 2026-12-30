#include <Geode/Geode.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#include <Geode/modify/EditorPauseLayer.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>
#include <map>
#include <random>
#include <set>

using namespace geode::prelude;

static constexpr auto SERVER = "https://mgyfcyveqliebsirrcgy.supabase.co/functions/v1/super-function";

static ccColor3B playerColor(std::string const& key) {
    ccColor3B colors[] = {{80,255,120},{80,200,255},{255,110,200},{255,200,60},{180,130,255},{255,100,90}};
    return colors[std::hash<std::string>{}(key) % 6];
}

static int randomInt(int min, int max) {
    static std::mt19937 gen{std::random_device{}()};
    return std::uniform_int_distribution<int>(min, max)(gen);
}

static std::string s_room; // set only when opened through the Collab menu
static bool s_hosting = false; // only the host uploads its song, settings and colors first

static std::string newCode() {
    std::string code;
    for (int i = 0; i < 10; i++) code += "abcdefghjkmnpqrstuvwxyz23456789"[randomInt(0, 30)];
    utils::clipboard::write(code);
    Notification::create("Room code copied, send it to your friends")->show();
    return code;
}

static void openShared(std::string const& code, bool host, GJGameLevel* source = nullptr,
    std::string const& header = "") {
    s_hosting = host;
    std::string name = "Collab " + code;
    s_room = code;
    auto level = GameLevelManager::sharedState()->createNewLevel();
    level->m_levelName = name;
    if (!header.empty()) level->m_levelString = header + ";"; // colors and settings load natively
        if (source) { // a copy, so the original stays untouched
            level->m_levelString = source->m_levelString;
            level->m_audioTrack = source->m_audioTrack;
            level->m_songID = source->m_songID;
            level->m_songIDs = source->m_songIDs;
            level->m_sfxIDs = source->m_sfxIDs;
        }
    CCDirector::sharedDirector()->replaceScene(
        CCTransitionFade::create(.5f, LevelEditorLayer::scene(level, false)));
}

// list of your own editor levels, five per page
class PickPopup : public geode::Popup {
    std::vector<GJGameLevel*> m_levels;
    CCMenu* m_list = nullptr;
    int m_page = 0;

    bool init() {
        if (!Popup::init(300.f, 250.f)) return false;
        this->setTitle("Pick a level", "goldFont.fnt");
        for (auto l : CCArrayExt<GJGameLevel*>(LocalLevelManager::sharedState()->m_localLevels)) {
            if (!std::string(l->m_levelName).starts_with("Collab ")) m_levels.push_back(l);
        }
        m_list = CCMenu::create();
        m_list->setPosition({0.f, 0.f});
        m_mainLayer->addChild(m_list);
        this->showPage();
        return true;
    }

    CCMenuItemSpriteExtra* button(char const* text, CCPoint pos, SEL_MenuHandler action) {
        auto item = CCMenuItemSpriteExtra::create(
            ButtonSprite::create(text, "bigFont.fnt", "GJ_button_01.png"), this, action);
        item->setScale(.65f);
        item->m_baseScale = .65f;
        item->setPosition(pos);
        m_list->addChild(item);
        return item;
    }

    void showPage() {
        m_list->removeAllChildren();
        float middle = m_mainLayer->getContentSize().width / 2;
        for (int row = 0; row < 5; row++) {
            int i = m_page * 5 + row;
            if (i >= static_cast<int>(m_levels.size())) break;
            std::string name = m_levels[i]->m_levelName;
            this->button(name.c_str(), {middle, 195.f - row * 33.f},
                menu_selector(PickPopup::onPick))->setTag(i);
        }
        if (m_page > 0) this->button("<", {35.f, 25.f}, menu_selector(PickPopup::onPrev));
        if ((m_page + 1) * 5 < static_cast<int>(m_levels.size()))
            this->button(">", {265.f, 25.f}, menu_selector(PickPopup::onNext));
    }

    void onPrev(CCObject*) { m_page--; this->showPage(); }
    void onNext(CCObject*) { m_page++; this->showPage(); }
    void onPick(CCObject* sender) {
        openShared(newCode(), true, m_levels[static_cast<CCNode*>(sender)->getTag()]);
    }

public:
    static PickPopup* create() {
        auto ret = new PickPopup;
        if (ret->init()) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
};

class CollabPopup : public geode::Popup {
    TextInput* m_input = nullptr;

    bool init() {
        if (!Popup::init(260.f, 190.f)) return false;
        this->setTitle("Friend Collab", "goldFont.fnt");
        auto size = m_mainLayer->getContentSize();

        m_input = TextInput::create(180.f, "Room code");
        m_input->setFilter("abcdefghijklmnopqrstuvwxyz0123456789");
        m_input->setMaxCharCount(12);
        m_input->setPosition({size.width / 2, 95.f});
        m_mainLayer->addChild(m_input);

        auto host = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("New level", "goldFont.fnt", "GJ_button_01.png"), this, menu_selector(CollabPopup::onHost));
        host->setPosition({size.width / 2 - 55, 35.f});
        m_buttonMenu->addChild(host);

        auto join = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Join", "goldFont.fnt", "GJ_button_02.png"), this, menu_selector(CollabPopup::onJoin));
        join->setPosition({size.width / 2 + 75, 35.f});
        m_buttonMenu->addChild(join);

        auto paste = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Paste code"), this, menu_selector(CollabPopup::onPaste));
        paste->setScale(.6f);
        paste->m_baseScale = .6f;
        paste->setPosition({size.width / 2, 65.f});
        m_buttonMenu->addChild(paste);

        auto mine = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Use my level", "goldFont.fnt", "GJ_button_03.png"),
            this, menu_selector(CollabPopup::onMine));
        mine->setScale(.7f);
        mine->m_baseScale = .7f;
        mine->setPosition({size.width / 2, 125.f});
        m_buttonMenu->addChild(mine);
        return true;
    }

    void onHost(CCObject*) { openShared(newCode(), true); }

    void onMine(CCObject*) { PickPopup::create()->show(); }

    void onPaste(CCObject*) {
        m_input->setString(utils::clipboard::read());
    }

    void onJoin(CCObject*) {
        std::string code = m_input->getString();
        if (code.size() < 6) {
            FLAlertLayer::create("Join", "Enter the room code from your host.", "OK")->show();
            return;
        }
        static auto* holder = new async::TaskHolder<web::WebResponse>();
        auto req = web::WebRequest();
        req.bodyJSON(matjson::makeObject({
            {"room", code}, {"name", ""}, {"session", "fetch"},
            {"since", 0}, {"ops", matjson::Value::array()}
        }));
        req.timeout(asp::Duration::fromSecs(30));
        Notification::create("Loading room...")->show();
        holder->spawn(req.post(SERVER), [code](web::WebResponse res) {
            auto parsed = res.json();
            if (!res.ok() || parsed.isErr()) {
                Notification::create("Could not reach the server")->show();
                return;
            }
            auto json = parsed.unwrap();
            std::string header;
            for (auto& op : json["ops"]) {
                if (op["id"].asString().unwrapOr("") == "header") header = op["data"].asString().unwrapOr("");
            }
            openShared(code, false, nullptr, header);
        });
    }

public:
    static CollabPopup* create() {
        auto ret = new CollabPopup;
        if (ret->init()) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
};

class $modify(CollabLevelPage, EditLevelLayer) {
    bool init(GJGameLevel* level) {
        if (!EditLevelLayer::init(level)) return false;
        if (std::string(level->m_levelName).starts_with("Collab ")) return true;
        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Host", "goldFont.fnt", "GJ_button_03.png"), this,
            menu_selector(CollabLevelPage::onHostThis));
        auto menu = CCMenu::createWithItem(button);
        menu->setPosition({45.f, 100.f});
        this->addChild(menu, 10);
        return true;
    }
    void onHostThis(CCObject*) { openShared(newCode(), true, m_level); }
};

class $modify(CollabBrowser, LevelBrowserLayer) {
    bool init(GJSearchObject* search) {
        if (!LevelBrowserLayer::init(search)) return false;
        if (search->m_searchType != SearchType::MyLevels) return true;
        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Collab", "goldFont.fnt", "GJ_button_03.png"), this, menu_selector(CollabBrowser::onCollab));
        auto menu = CCMenu::createWithItem(button);
        menu->setPosition({45.f, 100.f});
        this->addChild(menu, 10);
        return true;
    }
    void onCollab(CCObject*) { CollabPopup::create()->show(); }
};

struct Cursor {
    CCNode* node = nullptr;
    CCPoint target, shown; // level coordinates
    std::string name;
};

struct Synced {
    Ref<GameObject> obj;
    std::string data;
};

class $modify(CollabEditor, LevelEditorLayer) {
    struct Fields {
        async::TaskHolder<web::WebResponse> task;
        std::string room, session, song;
        std::map<std::string, Synced> objects;
        std::map<std::string, std::string> pending; // id -> data ("" = deleted)
        std::map<std::string, Cursor> cursors;
        std::map<std::string, std::vector<std::string>> selections; // player -> object ids
        std::string mySelection, guides;
        CCDrawNode* boxes = nullptr;
        bool host = false, sendHeader = false;
        std::string settings;
        std::map<int, std::string> colors;
        int tick = 0;
        CCLabelBMFont* players = nullptr;
        int64_t since = 0;
        int counter = 0;
    };

    bool init(GJGameLevel* level, bool noUI) {
        if (!LevelEditorLayer::init(level, noUI)) return false;
        if (s_room.empty()) return true;

        auto f = m_fields.self();
        f->room = s_room;
        s_room.clear();
        f->host = s_hosting;
        s_hosting = false;
        auto client = Mod::get()->getSavedValue<std::string>("client");
        if (client.empty()) {
            client = fmt::format("c{}", randomInt(100000000, 999999999));
            Mod::get()->setSavedValue("client", client);
        }
        f->session = fmt::format("{}-{}", client, randomInt(100000000, 999999999));
        f->song = this->songData();
        f->settings = this->settingsData();
        f->colors = this->colorData();
        f->guides = m_levelSettings->m_guidelineString;
        f->boxes = CCDrawNode::create();
        m_objectLayer->addChild(f->boxes, 9999);

        auto win = CCDirector::sharedDirector()->getWinSize();
        f->players = CCLabelBMFont::create("Connecting...", "chatFont.fnt");
        f->players->setAnchorPoint({0.f, 1.f});
        f->players->setPosition({55.f, win.height - 50.f});
        f->players->setScale(.6f);
        this->addChild(f->players, 100);

        this->schedule(schedule_selector(CollabEditor::syncTick), .25f);
        this->schedule(schedule_selector(CollabEditor::drawCursors));
        return true;
    }

    std::string songData() {
        return fmt::format("{},{}", static_cast<int>(m_level->m_audioTrack),
            static_cast<int>(m_level->m_songID));
    }

    std::string settingsData() {
        auto s = m_levelSettings;
        return fmt::format("{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{}",
            s->m_startMode, static_cast<int>(s->m_startSpeed), int(s->m_startMini), int(s->m_startDual),
            int(s->m_mirrorMode), int(s->m_rotateGameplay), int(s->m_twoPlayerMode), int(s->m_platformerMode),
            s->m_songOffset, int(s->m_fadeIn), int(s->m_fadeOut), s->m_backgroundIndex, s->m_groundIndex,
            s->m_middleGroundIndex, s->m_fontIndex, s->m_groundLineIndex, int(s->m_isFlipped),
            int(s->m_reverseGameplay));
    }

    void applySettings(std::string const& data) {
        std::vector<float> v;
        for (auto const& part : utils::string::split(data, ",")) {
            v.push_back(utils::numFromString<float>(part).unwrapOr(0.f));
        }
        if (v.size() != 18) return;
        auto s = m_levelSettings;
        s->m_startMode = v[0]; s->m_startSpeed = static_cast<Speed>(int(v[1]));
        s->m_startMini = v[2]; s->m_startDual = v[3]; s->m_mirrorMode = v[4];
        s->m_rotateGameplay = v[5]; s->m_twoPlayerMode = v[6]; s->m_platformerMode = v[7];
        s->m_songOffset = v[8]; s->m_fadeIn = v[9]; s->m_fadeOut = v[10];
        s->m_backgroundIndex = v[11]; s->m_groundIndex = v[12]; s->m_middleGroundIndex = v[13];
        s->m_fontIndex = v[14]; s->m_groundLineIndex = v[15]; s->m_isFlipped = v[16];
        s->m_reverseGameplay = v[17];
        this->levelSettingsUpdated();
    }

    static std::vector<int> channels() {
        std::vector<int> ids = {1000, 1001, 1002, 1003, 1004, 1009, 1013, 1014};
        for (int i = 1; i < 1000; i++) ids.push_back(i);
        return ids;
    }

    std::map<int, std::string> colorData() {
        std::map<int, std::string> out;
        for (int id : channels()) {
            auto c = m_effectManager->getColorAction(id);
            if (!c) continue;
            auto hsv = c->m_copyHSV;
            out[id] = fmt::format("{},{},{},{},{},{},{},{},{},{},{},{};", id, c->m_fromColor.r,
                c->m_fromColor.g, c->m_fromColor.b, int(c->m_blending), c->m_fromOpacity,
                c->m_copyID, hsv.h, hsv.s, hsv.v, int(hsv.absoluteSaturation),
                int(hsv.absoluteBrightness));
        }
        return out;
    }

    void applyColors(std::string const& data) {
        for (auto const& entry : utils::string::split(data, ";")) {
            auto v = utils::string::split(entry, ",");
            if (v.size() != 12) continue;
            auto num = [&](int i) { return utils::numFromString<float>(v[i]).unwrapOr(0.f); };
            int id = int(num(0));
            auto c = m_effectManager->getColorAction(id);
            if (!c) {
                c = ColorAction::create();
                c->m_colorID = id;
            }
            c->m_fromColor = {GLubyte(num(1)), GLubyte(num(2)), GLubyte(num(3))};
            c->m_color = c->m_fromColor;
            c->m_toColor = c->m_fromColor;
            c->m_blending = num(4) != 0;
            c->m_fromOpacity = num(5);
            c->m_toOpacity = num(5);
            c->m_copyID = int(num(6));
            c->m_copyHSV.h = num(7);
            c->m_copyHSV.s = num(8);
            c->m_copyHSV.v = num(9);
            c->m_copyHSV.absoluteSaturation = num(10) != 0;
            c->m_copyHSV.absoluteBrightness = num(11) != 0;
            c->m_copyColorCalculated = false;
            m_effectManager->setColorAction(c, id); // always register the channel
        }
    }

    std::string headerData() {
        std::string all = this->getLevelString();
        return all.substr(0, all.find(';'));
    }

    // collect what changed locally since the last tick
    void scan() {
        auto f = m_fields.self();
        std::map<GameObject*, std::string> known;
        for (auto& [id, s] : f->objects) known[s.obj.data()] = id;

        std::set<std::string> alive;
        for (auto obj : CCArrayExt<GameObject*>(m_objects)) {
            std::string data = obj->getSaveString(this);
            auto it = known.find(obj);
            std::string id = it != known.end() ? it->second
                : fmt::format("{}_{}", f->session, ++f->counter);
            alive.insert(id);
            auto& s = f->objects[id];
            if (s.data != data) {
                s = {obj, data};
                f->pending[id] = data;
            }
        }
        for (auto it = f->objects.begin(); it != f->objects.end();) {
            if (alive.count(it->first)) { ++it; continue; }
            f->pending[it->first] = "";
            it = f->objects.erase(it);
        }

        auto song = this->songData();
        if (song != f->song) {
            f->song = song;
            f->pending["song"] = song;
        }
        auto settings = this->settingsData();
        if (settings != f->settings) f->pending["settings"] = f->settings = settings;
        std::string guides = m_levelSettings->m_guidelineString;
        if (guides != f->guides) f->pending["guides"] = f->guides = guides;
        for (auto& [id, value] : this->colorData()) {
            auto& old = f->colors[id];
            if (old == value) continue;
            // don't upload untouched white channels
            bool untouched = old.empty() && id < 1000 &&
                value.starts_with(fmt::format("{},255,255,255,0,1,0,", id));
            old = value;
            if (!untouched) f->pending[fmt::format("color:{}", id)] = value;
        }
    }

    void syncTick(float) {
        auto f = m_fields.self();
        if (m_playbackMode != PlaybackMode::Not || f->task.isPending()) return;
        // scan twice a second, send the cursor up to four times a second
        // big levels are scanned less often to avoid lag
        int every = 2 + m_objects->count() / 1500;
        if (f->since > 0 && ++f->tick % every == 0) {
            this->scan();
            bool changed = f->sendHeader;
            for (auto& [id, value] : f->pending) {
                if (id == "settings" || id.starts_with("color:")) changed = true;
            }
            if (changed) f->pending["header"] = this->headerData();
            f->sendHeader = false;
        }

        f->task.spawn(this->makeRequest().post(SERVER),
            [this](web::WebResponse res) { this->onSync(res); });
    }

    // send the latest edits when the pause menu opens, before the editor can close
    void flush() {
        auto f = m_fields.self();
        if (f->room.empty() || f->since == 0) return;
        this->scan();
        static auto* holder = new async::TaskHolder<web::WebResponse>();
        holder->spawn(this->makeRequest().post(SERVER), [](web::WebResponse) {});
    }

    web::WebRequest makeRequest() {
        auto f = m_fields.self();
        auto screen = CCDirector::sharedDirector()->getWinSize() / 2;
        CCPoint pointer = {screen.width, screen.height};
#ifdef GEODE_IS_DESKTOP
        pointer = geode::cocos::getMousePos();
#endif
        auto cursor = m_objectLayer->convertToNodeSpace(pointer);

        std::string selected;
        std::map<GameObject*, std::string> ids;
        auto picked = m_editorUI->getSelectedObjects();
        if (picked && picked->count() > 0 && picked->count() <= 100) {
            for (auto& [id, o] : f->objects) ids[o.obj.data()] = id;
            for (auto obj : CCArrayExt<GameObject*>(picked)) {
                if (ids.count(obj)) selected += ids[obj] + ",";
            }
        }
        if (f->since > 0 && selected != f->mySelection) {
            f->mySelection = selected;
            f->pending["sel:" + f->session.substr(0, 10)] = selected;
        }

        auto ops = matjson::Value::array();
        for (auto& [id, data] : f->pending) {
            ops.push(matjson::makeObject({{"id", id}, {"data", data}}));
        }
        std::string name = GJAccountManager::sharedState()->m_username;
        if (name.empty()) name = std::string(GameManager::sharedState()->m_playerName);

        auto req = web::WebRequest();
        req.bodyJSON(matjson::makeObject({
            {"room", f->room}, {"name", name}, {"session", f->session},
            {"since", f->since}, {"ops", ops}, {"x", cursor.x}, {"y", cursor.y}
        }));
        req.timeout(asp::Duration::fromSecs(30));
        return req;
    }

    void onSync(web::WebResponse& res) {
        auto f = m_fields.self();
        auto parsed = res.json();
        if (!res.ok() || parsed.isErr()) {
            f->players->setString(fmt::format("Server error {}", res.code()).c_str());
            return;
        }
        if (m_playbackMode != PlaybackMode::Not) return; // fetch again after playtest
        auto json = parsed.unwrap();

        bool first = f->since == 0;
        f->pending.clear();

        for (auto& op : json["ops"]) {
            auto id = op["id"].asString().unwrapOr("");
            auto data = op["data"].asString().unwrapOr("");
            auto who = op["name"].asString().unwrapOr("?");
            if (id == "header") continue; // used when joining
            else if (id == "song") this->applySong(data);
            else if (id == "settings") { this->applySettings(data); f->settings = this->settingsData(); }
            else if (id == "guides") {
                m_levelSettings->m_guidelineString = data;
                f->guides = data;
            }
            else if (id.starts_with("sel:")) {
                f->selections[id.substr(4)] = utils::string::split(data, ",");
            }
            else if (id.starts_with("color:")) {
                this->applyColors(data);
                int channel = utils::numFromString<int>(id.substr(6)).unwrapOr(0);
                f->colors[channel] = this->colorData()[channel];
            }
            else if (!id.empty()) this->applyObject(id, data);
        }

        if (first && f->host) {
            std::set<std::string> received;
            for (auto& op : json["ops"]) received.insert(op["id"].asString().unwrapOr(""));
            if (!received.count("song")) f->song = "";
            if (!received.count("settings")) f->settings = "";
            if (!received.count("guides")) f->guides = "";
            if (!received.count("color:1000")) f->colors.clear();
            if (!received.count("header")) f->sendHeader = true;
        }

        // since = 1 means "connected" even while the room is still empty
        f->since = std::max<int64_t>(1, json["seq"].asInt().unwrapOr(1));

        std::string text = "Room: " + f->room;
        std::set<std::string> online;
        for (auto& p : json["players"]) {
            auto name = p["name"].asString().unwrapOr("?");
            auto session = p["session"].asString().unwrapOr("");
            if (name.empty()) continue;
            text += "\n" + name;
            if (session == f->session) { text += " (you)"; continue; }
            // an earlier visit of yours that the server still lists
            if (session.starts_with(f->session.substr(0, 11))) {
                text.erase(text.size() - name.size() - 1);
                continue;
            }
            online.insert(session);
            this->moveCursor(session, name, {
                static_cast<float>(p["x"].asDouble().unwrapOr(0)),
                static_cast<float>(p["y"].asDouble().unwrapOr(0))});
        }
        for (auto it = f->cursors.begin(); it != f->cursors.end();) {
            if (online.count(it->first)) { ++it; continue; }
            it->second.node->removeFromParent();
            it = f->cursors.erase(it);
        }
        f->players->setString(text.c_str());
    }

    void moveCursor(std::string const& session, std::string const& name, CCPoint pos) {
        auto& c = m_fields->cursors[session];
        if (!c.node) {
            auto fill = ccc4FFromccc3B(playerColor(name));
            ccColor4F white = {1.f, 1.f, 1.f, 1.f};
            c.node = CCNode::create();
            c.name = name;
            auto arrow = CCDrawNode::create();
            CCPoint p[] = {{0, 0}, {0, -17}, {4, -13}, {7, -20}, {10, -19}, {7, -12}, {12, -12}};
            CCPoint parts[3][3] = {{p[0], p[1], p[2]}, {p[0], p[2], p[5]}, {p[0], p[5], p[6]}};
            for (auto& t : parts) arrow->drawPolygon(t, 3, fill, 0.f, fill);
            CCPoint tail[] = {p[2], p[3], p[4], p[5]};
            arrow->drawPolygon(tail, 4, fill, 0.f, fill);
            for (int i = 0; i < 7; i++) arrow->drawSegment(p[i], p[(i + 1) % 7], .7f, white);
            c.node->addChild(arrow);
            auto label = CCLabelBMFont::create(name.c_str(), "bigFont.fnt");
            label->setScale(.3f);
            label->setAnchorPoint({0.f, 0.f});
            label->setPosition({4.f, 2.f});
            c.node->addChild(label);
            this->addChild(c.node, 100);
            c.shown = pos;
        }
        c.target = pos;
    }

    void drawCursors(float dt) {
        auto f = m_fields.self();
        f->boxes->clear();
        for (auto& [session, c] : f->cursors) {
            if (m_playbackMode != PlaybackMode::Not) break;
            auto color = ccc4FFromccc3B(playerColor(c.name));
            for (auto const& id : f->selections[session.substr(0, 10)]) {
                auto it = f->objects.find(id);
                if (it == f->objects.end()) continue;
                auto pos = it->second.obj->getPosition();
                CCPoint a = pos + CCPoint{-16.f, -16.f}, b = pos + CCPoint{16.f, -16.f};
                CCPoint d = pos + CCPoint{16.f, 16.f}, e = pos + CCPoint{-16.f, 16.f};
                f->boxes->drawSegment(a, b, 1.f, color);
                f->boxes->drawSegment(b, d, 1.f, color);
                f->boxes->drawSegment(d, e, 1.f, color);
                f->boxes->drawSegment(e, a, 1.f, color);
            }
        }
        for (auto& [session, c] : m_fields->cursors) {
            c.node->setVisible(m_playbackMode == PlaybackMode::Not);
            c.shown = c.shown + (c.target - c.shown) * std::min(1.f, dt * 14.f);
            c.node->setPosition(this->convertToNodeSpace(m_objectLayer->convertToWorldSpace(c.shown)));
        }
    }

    void applySong(std::string const& data) {
        auto comma = data.find(',');
        if (comma == std::string::npos) return;
        m_level->m_audioTrack = utils::numFromString<int>(data.substr(0, comma)).unwrapOr(0);
        m_level->m_songID = utils::numFromString<int>(data.substr(comma + 1)).unwrapOr(0);
        m_fields->song = data;
        int song = m_level->m_songID;
        auto music = MusicDownloadManager::sharedState();
        if (song > 0 && !music->isSongDownloaded(song)) {
            music->downloadSong(song);
            Notification::create("Downloading your friend's song...")->show();
        }
    }

    // removing an object that already left the level crashes the game
    void removeSafe(GameObject* obj) {
        if (!obj || !m_objects->containsObject(obj)) return;
        if (obj->m_isSelected) m_editorUI->deselectAll();
        this->removeObject(obj, true);
    }

    void applyObject(std::string const& id, std::string const& data) {
        auto f = m_fields.self();
        auto it = f->objects.find(id);
        if (it != f->objects.end()) {
            if (it->second.data == data) return;
            this->removeSafe(it->second.obj.data());
            f->objects.erase(it);
        }
        if (data.empty()) return;

        auto made = this->createObjectsFromString(data + ";", true, true);
        if (!made || made->count() == 0) return;
        auto obj = static_cast<GameObject*>(made->objectAtIndex(0));
        // store our own version of the string so it is not sent back
        f->objects[id] = {obj, std::string(obj->getSaveString(this))};
    }
};

class $modify(CollabPause, EditorPauseLayer) {
    bool init(LevelEditorLayer* layer) {
        if (!EditorPauseLayer::init(layer)) return false;
        static_cast<CollabEditor*>(layer)->flush();
        return true;
    }
};
