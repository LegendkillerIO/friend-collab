#include <Geode/Geode.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>
#include <map>

using namespace geode::prelude;

class $modify(CollabEditor, LevelEditorLayer) {
    struct Fields {
        async::TaskHolder<web::WebResponse> task;
        std::map<int, std::string> applied; // last data received per player
        bool hasBuilt = false;
    };

    bool init(GJGameLevel* level, bool noUI) {
        if (!LevelEditorLayer::init(level, noUI)) return false;
        if (Mod::get()->getSettingValue<bool>("enabled")) {
            m_currentLayer = Mod::get()->getSettingValue<int64_t>("part");
            this->schedule(schedule_selector(CollabEditor::syncTick), 3.f);
        }
        return true;
    }

    std::vector<GameObject*> objectsOnLayer(int layer) {
        std::vector<GameObject*> out;
        for (auto obj : CCArrayExt<GameObject*>(m_objects)) {
            if (obj->m_editorLayer == layer) out.push_back(obj);
        }
        return out;
    }

    void syncTick(float) {
        if (m_playbackMode != PlaybackMode::Not || m_fields->task.isPending()) return;

        int mine = Mod::get()->getSettingValue<int64_t>("part");
        std::string data;
        for (auto obj : objectsOnLayer(mine)) {
            data += std::string(obj->getSaveString(this));
            data += ';';
        }
        // never wipe the server copy just because a fresh level is empty
        if (!data.empty()) m_fields->hasBuilt = true;

        auto url = fmt::format("{}/{}/{}",
            Mod::get()->getSettingValue<std::string>("server"),
            Mod::get()->getSettingValue<std::string>("room"),
            m_fields->hasBuilt ? mine : 0); // 0 = download only

        auto req = web::WebRequest();
        req.bodyString(data);
        req.timeout(asp::Duration::fromSecs(5));
        m_fields->task.spawn(req.post(url), [this, mine](web::WebResponse res) {
            if (!res.ok() || m_playbackMode != PlaybackMode::Not) return;
            auto body = res.string();
            if (body.isErr()) return;
            this->applyRemote(body.unwrap(), mine);
        });
    }

    void applyRemote(std::string const& body, int mine) {
        size_t start = 0;
        while (start < body.size()) {
            size_t end = body.find('\n', start);
            if (end == std::string::npos) break;
            auto line = body.substr(start, end - start);
            start = end + 1;

            if (line.find('\t') != 1) continue;
            int part = line[0] - '0';
            if (part < 1 || part > 8 || part == mine) continue;

            auto data = line.substr(2);
            if (m_fields->applied[part] == data) continue;

            m_editorUI->deselectAll();
            for (auto obj : objectsOnLayer(part)) this->removeObject(obj, true);
            if (!data.empty()) this->createObjectsFromString(data, true, true);
            m_fields->applied[part] = data;
        }
    }
};
