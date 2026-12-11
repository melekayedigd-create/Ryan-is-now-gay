#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <sstream>
#include "net.hpp"

using namespace geode::prelude;

class $modify(DuoPlayLayer, PlayLayer) {
    struct Fields {
        Net net;
        int role = 0;        // 0 = player 1, 1 = player 2
        int run = 0;         // attempt number shared by both devices
        bool partner = false;
        bool remoteInput = false;
        bool remoteDeath = false;
        float timer = 0.f;
        CCLabelBMFont* label = nullptr;
    };

    PlayerObject* mine() { return m_fields->role == 0 ? m_player1 : m_player2; }
    PlayerObject* theirs() { return m_fields->role == 0 ? m_player2 : m_player1; }

    void status(char const* text) {
        if (m_fields->label) m_fields->label->setString(text);
    }

    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) return false;
        auto mod = Mod::get();
        if (!mod->getSettingValue<bool>("enabled")) return true;
        if (!m_levelSettings || !m_levelSettings->m_twoPlayerMode) return true;

        auto win = CCDirector::get()->getWinSize();
        auto label = CCLabelBMFont::create("Connecting...", "bigFont.fnt");
        label->setScale(0.35f);
        label->setOpacity(160);
        label->setPosition({ win.width / 2, win.height - 12 });
        this->addChild(label, 1000);
        m_fields->label = label;

        auto ip = mod->getSettingValue<std::string>("server-ip");
        auto port = static_cast<int>(mod->getSettingValue<int64_t>("port"));
        if (!m_fields->net.open(ip, port)) {
            status("Duo Rooms: cannot reach server");
            return true;
        }
        // The level ID is part of the room, so both must open the same level
        m_fields->net.send(fmt::format("J {}:{}",
            mod->getSettingValue<std::string>("room"), level->m_levelID.value()));
        return true;
    }

    void handleLine(std::string const& line) {
        std::istringstream in(line);
        char type = 0;
        in >> type;
        auto f = m_fields.self();
        if (type == 'R') {
            in >> f->role;
            status("Waiting for partner...");
        } else if (type == 'S') {
            f->partner = true;
            this->resetLevel();
            f->run = 0;
            status(f->role == 0 ? "You are Player 1" : "You are Player 2");
        } else if (type == 'L') {
            f->partner = false;
            status("Partner left");
        } else if (type == 'F') {
            status("Room is full");
        } else if (type == 'I') {
            int down = 0, button = 0;
            in >> down >> button;
            f->remoteInput = true;
            this->handleButton(down != 0, button, f->role != 0);
            f->remoteInput = false;
        } else if (type == 'P' || type == 'D') {
            int run = 0;
            in >> run;
            if (run < f->run) return;   // old attempt
            if (run > f->run) {         // partner restarted first
                this->resetLevel();
                f->run = run;
            }
            if (type == 'D') {
                f->remoteDeath = true;
                this->destroyPlayer(m_player1, nullptr);
                f->remoteDeath = false;
                return;
            }
            float x = 0, y = 0, rot = 0;
            double vy = 0;
            in >> x >> y >> vy >> rot;
            auto p = theirs();
            if (!p || !in) return;
            // In classic levels x stays local so the camera does not jitter
            bool plat = m_level->isPlatformer();
            p->setPosition({ plat ? x : p->getPositionX(), y });
            p->m_yVelocity = vy;
            p->setRotation(rot);
        }
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto f = m_fields.self();
        if (!f->net.connected()) return;
        for (auto const& line : f->net.poll()) handleLine(line);
        if (!f->net.connected()) {
            f->partner = false;
            status("Disconnected");
            return;
        }

        f->timer += dt;
        auto p = mine();
        if (!f->partner || !p || p->m_isDead || f->timer < 1.f / 30.f) return;
        f->timer = 0.f;
        f->net.send(fmt::format("P {} {} {} {} {}", f->run,
            p->getPositionX(), p->getPositionY(), p->m_yVelocity, p->getRotation()));
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        auto f = m_fields.self();
        if (!f->partner || (object && object == m_anticheatSpike)) {
            return PlayLayer::destroyPlayer(player, object);
        }
        if (!f->remoteDeath) {
            // Only the owner of a player decides when it dies
            if (player != mine()) return;
            if (!player->m_isDead) f->net.send(fmt::format("D {}", f->run));
        }
        PlayLayer::destroyPlayer(player, object);
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->run++;
    }
};

class $modify(DuoInput, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        auto pl = PlayLayer::get();
        if (pl && static_cast<GJBaseGameLayer*>(pl) == this) {
            auto f = static_cast<DuoPlayLayer*>(pl)->m_fields.self();
            if (f->partner && !f->remoteInput) {
                // Any tap or key on this device controls your own player
                isPlayer1 = f->role == 0;
                f->net.send(fmt::format("I {} {}", down ? 1 : 0, button));
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};
