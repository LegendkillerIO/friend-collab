#include <Geode/Geode.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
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

static void openShared(std::string const& code) {
    std::string name = "Collab " + code;
    GJGameLevel* level = nullptr;
    for (auto l : CCArrayExt<GJGameLevel*>(LocalLevelManager::sharedState()->m_localLevels)) {
        if (std::string(l->m_levelName) == name) level = l;
    }
    if (!level) {
        level = GameLevelManager::sharedState()->createNewLevel();
        level->m_levelName = name;
    }
    CCDirector::sharedDirector()->replaceScene(
        CCTransitionFade::create(.5f, LevelEditorLayer::scene(level, false)));
}

class CollabPopup : public geode::Popup {
    TextInput* m_input = nullptr;

    bool init() {
        if (!Popup::init(260.f, 170.f)) return false;
        this->setTitle("Friend Collab", "goldFont.fnt");
        auto size = m_mainLayer->getContentSize();

        m_input = TextInput::create(180.f, "Room code");
        m_input->setFilter("abcdefghijklmnopqrstuvwxyz0123456789");
        m_input->setMaxCharCount(12);
        m_input->setPosition({size.width / 2, 95.f});
        m_mainLayer->addChild(m_input);

        auto host = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Host", "goldFont.fnt", "GJ_button_01.png"), this, menu_selector(CollabPopup::onHost));
        host->setPosition({size.width / 2 - 60, 40.f});
        m_buttonMenu->addChild(host);

        auto join = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Join", "goldFont.fnt", "GJ_button_02.png"), this, menu_selector(CollabPopup::onJoin));
        join->setPosition({size.width / 2 + 70, 40.f});
        m_buttonMenu->addChild(join);

        auto paste = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Paste code"), this, menu_selector(CollabPopup::onPaste));
        paste->setScale(.6f);
        paste->m_baseScale = .6f;
        paste->setPosition({size.width / 2, 65.f});
        m_buttonMenu->addChild(paste);
        return true;
    }

    void onHost(CCObject*) {
        std::string code;
        char const* chars = "abcdefghjkmnpqrstuvwxyz23456789";
        for (int i = 0; i < 10; i++) code += chars[randomInt(0, 30)];
        utils::clipboard::write(code);
        Notification::create("Room code copied, send it to your friends")->show();
        openShared(code);
    }

    void onPaste(CCObject*) {
        m_input->setString(utils::clipboard::read());
    }

    void onJoin(CCObject*) {
        std::string code = m_input->getString();
        if (code.size() < 6) {
            FLAlertLayer::create("Join", "Enter the room code from your host.", "OK")->show();
            return;
        }
        openShared(code);
    }

public:
    static CollabPopup* create() {
        auto ret = new CollabPopup;
        if (ret->init()) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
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
        std::map<std::string, CCNode*> cursors;
        std::string settings, colors;
        int tick = 0;
        CCLabelBMFont* players = nullptr;
        int64_t since = 0;
        int counter = 0;
    };

    bool init(GJGameLevel* level, bool noUI) {
        if (!LevelEditorLayer::init(level, noUI)) return false;
        std::string name = level->m_levelName;
        if (!name.starts_with("Collab ")) return true;

        auto f = m_fields.self();
        f->room = name.substr(7);
        f->session = fmt::format("s{}", randomInt(100000000, 999999999));
        f->song = this->songData();
        f->settings = this->settingsData();
        f->colors = this->colorData();

        auto win = CCDirector::sharedDirector()->getWinSize();
        f->players = CCLabelBMFont::create("Connecting...", "chatFont.fnt");
        f->players->setAnchorPoint({0.f, 1.f});
        f->players->setPosition({55.f, win.height - 50.f});
        f->players->setScale(.6f);
        this->addChild(f->players, 100);

        this->schedule(schedule_selector(CollabEditor::syncTick), .5f);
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
        for (int i = 1; i < 100; i++) ids.push_back(i);
        return ids;
    }

    std::string colorData() {
        std::string out;
        for (int id : channels()) {
            auto c = m_effectManager->getColorAction(id);
            if (!c) continue;
            out += fmt::format("{},{},{},{},{},{};", id, c->m_fromColor.r, c->m_fromColor.g,
                c->m_fromColor.b, int(c->m_blending), c->m_fromOpacity);
        }
        return out;
    }

    void applyColors(std::string const& data) {
        for (auto const& entry : utils::string::split(data, ";")) {
            auto v = utils::string::split(entry, ",");
            if (v.size() != 6) continue;
            auto num = [&](int i) { return utils::numFromString<float>(v[i]).unwrapOr(0.f); };
            auto c = m_effectManager->getColorAction(int(num(0)));
            if (!c) continue;
            c->m_fromColor = {GLubyte(num(1)), GLubyte(num(2)), GLubyte(num(3))};
            c->m_color = c->m_fromColor;
            c->m_blending = num(4) != 0;
            c->m_fromOpacity = num(5);
        }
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
        auto colors = this->colorData();
        if (colors != f->colors) f->pending["colors"] = f->colors = colors;
    }

    void syncTick(float) {
        auto f = m_fields.self();
        if (m_playbackMode != PlaybackMode::Not || f->task.isPending()) return;
        // scan once a second, send the cursor twice a second
        if (f->since > 0 && ++f->tick % 2 == 0) this->scan();

        auto screen = CCDirector::sharedDirector()->getWinSize() / 2;
        CCPoint pointer = {screen.width, screen.height};
#ifdef GEODE_IS_DESKTOP
        pointer = geode::cocos::getMousePos();
#endif
        auto cursor = m_objectLayer->convertToNodeSpace(pointer);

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
        req.timeout(asp::Duration::fromSecs(10));
        f->task.spawn(req.post(SERVER),
            [this](web::WebResponse res) { this->onSync(res); });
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

        // joining a room that has content: the server copy replaces the local one
        if (first && json["ops"].size() > 0) {
            m_editorUI->deselectAll();
            std::vector<GameObject*> old;
            for (auto obj : CCArrayExt<GameObject*>(m_objects)) old.push_back(obj);
            for (auto obj : old) this->removeObject(obj, true);
            f->objects.clear();
        }

        for (auto& op : json["ops"]) {
            auto id = op["id"].asString().unwrapOr("");
            auto data = op["data"].asString().unwrapOr("");
            auto who = op["name"].asString().unwrapOr("?");
            if (id == "song") this->applySong(data);
            else if (id == "settings") { this->applySettings(data); f->settings = this->settingsData(); }
            else if (id == "colors") { this->applyColors(data); f->colors = this->colorData(); }
            else if (!id.empty()) this->applyObject(id, data);
        }

        // since = 1 means "connected" even while the room is still empty
        f->since = std::max<int64_t>(1, json["seq"].asInt().unwrapOr(1));

        std::string text = "Room: " + f->room;
        std::set<std::string> online;
        for (auto& p : json["players"]) {
            auto name = p["name"].asString().unwrapOr("?");
            auto session = p["session"].asString().unwrapOr("");
            text += "\n" + name;
            if (session == f->session) { text += " (you)"; continue; }
            online.insert(session);
            this->moveCursor(session, name, {
                static_cast<float>(p["x"].asDouble().unwrapOr(0)),
                static_cast<float>(p["y"].asDouble().unwrapOr(0))});
        }
        for (auto it = f->cursors.begin(); it != f->cursors.end();) {
            if (online.count(it->first)) { ++it; continue; }
            it->second->removeFromParent();
            it = f->cursors.erase(it);
        }
        f->players->setString(text.c_str());
    }

    void moveCursor(std::string const& session, std::string const& name, CCPoint pos) {
        auto& node = m_fields->cursors[session];
        if (!node) {
            auto color = playerColor(name);
            node = CCNode::create();
            auto arrow = CCDrawNode::create();
            CCPoint points[] = {{0.f, 0.f}, {0.f, -18.f}, {13.f, -13.f}};
            arrow->drawPolygon(points, 3, ccc4FFromccc3B(color), 1.f, {0.f, 0.f, 0.f, 1.f});
            node->addChild(arrow);
            auto label = CCLabelBMFont::create(name.c_str(), "bigFont.fnt");
            label->setScale(.35f);
            label->setColor(color);
            label->setAnchorPoint({.5f, 0.f});
            label->setPosition({0.f, 3.f});
            node->addChild(label);
            node->setPosition(pos);
            m_objectLayer->addChild(node, 10000);
        }
        node->setScale(1.f / m_objectLayer->getScale()); // same size at any zoom
        node->stopAllActions();
        node->runAction(CCMoveTo::create(.5f, pos));
    }

    void applySong(std::string const& data) {
        auto comma = data.find(',');
        if (comma == std::string::npos) return;
        m_level->m_audioTrack = utils::numFromString<int>(data.substr(0, comma)).unwrapOr(0);
        m_level->m_songID = utils::numFromString<int>(data.substr(comma + 1)).unwrapOr(0);
        m_fields->song = data;
        Notification::create("Song changed (download it in the song menu)")->show();
    }

    void applyObject(std::string const& id, std::string const& data) {
        auto f = m_fields.self();
        auto it = f->objects.find(id);
        if (it != f->objects.end()) {
            if (it->second.data == data) return;
            if (it->second.obj->m_isSelected) m_editorUI->deselectAll();
            this->removeObject(it->second.obj.data(), true);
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
