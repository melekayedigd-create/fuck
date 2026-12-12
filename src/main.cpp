// auto deco 2.1  (single-sound "crash" edition) — Geode 6.1 / GD 2.2091
//
// Uses ONLY one sound: resources/terror-stab.ogg
//
// Every launch: black screen -> one small line in the middle -> jumpscare with
// your scream -> the game crashes. No reveal, no skip. Repeats on every launch
// until the mod file is removed (or Geode safe mode disables it).
//
// SAFETY: nothing is written anywhere (no save data, settings, files, or saved
// values). The crash is std::abort(), an immediate process kill, so GD never
// runs its save code — your save files are untouched. Remove the mod and nothing
// of it remains.

// Edit the on-screen line here:
#define TERROR_TEXT "you shouldn't have opened this."
// Seconds the scream + jumpscare run before the game crashes.
// Your clip is ~11 s; raise this toward 11 to hear more of it before the crash.
#define CRASH_AFTER_SCREAM 4.0f

#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <random>
#include <vector>

using namespace geode::prelude;

namespace {

std::mt19937& rng() { static std::mt19937 g{std::random_device{}()}; return g; }
float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng()); }
int   rndi(int a, int b)    { return std::uniform_int_distribution<int>(a, b)(rng()); }
bool  chance(float p)       { return rnd(0.f, 1.f) < p; }

char const* scareImage(int i) {
    switch (i % 3) {
        case 0:  return "deco-pack-1.png"_spr;
        case 1:  return "deco-pack-2.png"_spr;
        default: return "deco-pack-3.png"_spr;
    }
}

// Play the bundled sound. GD's playEffect() runs the name through its own file
// lookup, which does NOT reliably open an absolute mod path (it fails silently on
// Android) — that was the "no sound" bug. So we drive the raw FMOD system
// directly with the real file path, and play on the master channel group so it is
// audible regardless of GD's SFX volume. playEffect is only a last-ditch fallback.
void playModSound(float volume) {
    auto engine = FMODAudioEngine::sharedEngine();
    if (!engine) { log::warn("auto deco: no audio engine"); return; }

    // Resolve the file through the SAME file system the (working) images use,
    // so we know the path is valid; fall back to the resources dir.
    std::string rel = std::string(GEODE_MOD_ID) + "/terror-stab.ogg";
    std::string path = CCFileUtils::get()->fullPathForFilename(rel.c_str(), false);
    if (path.empty() || path == rel)
        path = (Mod::get()->getResourcesDir() / "terror-stab.ogg").string();
    log::info("auto deco: resolved sound path = {}", path);

    bool played = false;
    if (engine->m_system) {
        FMOD::Sound* sound = nullptr;
        auto res = engine->m_system->createSound(path.c_str(), FMOD_DEFAULT, nullptr, &sound);
        log::info("auto deco: createSound result = {}", static_cast<int>(res));
        if (res == FMOD_OK && sound) {
            FMOD::Channel* channel = nullptr;
            // play through GD's own sound-effect channel group so it reaches output
            engine->m_system->playSound(sound, engine->m_globalChannel, false, &channel);
            if (channel) { channel->setVolume(volume); channel->setPaused(false); }
            played = true;
            log::info("auto deco: played via FMOD system");
        }
    } else {
        log::warn("auto deco: engine->m_system is null");
    }

    if (!played) {
        log::warn("auto deco: FMOD direct failed, trying playEffect");
        engine->playEffect(path);
    }

    // DIAGNOSTIC: a built-in GD sound. If you hear THIS click/boom but not the
    // scream, GD audio works and only our file is the problem. If you hear
    // nothing at all, the tablet's game SFX volume is off.
    engine->playEffect("playSound_01.ogg");
}

bool s_running = false;

class CrashIntro : public CCLayer {
public:
    static CrashIntro* create(MenuLayer* menu) {
        auto r = new CrashIntro();
        if (r->init(menu)) { r->autorelease(); return r; }
        delete r;
        return nullptr;
    }

    bool init(MenuLayer* menu) {
        if (!CCLayer::init()) return false;
        m_menu = menu;
        m_win = CCDirector::sharedDirector()->getWinSize();
        this->setContentSize(m_win);
        this->setTouchEnabled(true);
        this->setTouchMode(kCCTouchesOneByOne);

        m_content = CCNode::create();
        this->addChild(m_content);

        m_bg = CCLayerColor::create({0, 0, 0, 255}, m_win.width * 1.4f, m_win.height * 1.4f);
        m_bg->setPosition({-m_win.width * 0.2f, -m_win.height * 0.2f});
        m_content->addChild(m_bg, 0);

        m_fx = CCNode::create();
        m_content->addChild(m_fx, 9);

        for (int i = 0; i < 70; i++) {
            auto n = CCLayerColor::create({255, 255, 255, 255}, 4, 2);
            n->setVisible(false);
            m_content->addChild(n, 5);
            m_noise.push_back(n);
        }

        auto lines = CCNode::create();
        for (float y = 0; y < m_win.height; y += 3.f) {
            auto l = CCLayerColor::create({0, 0, 0, 70}, m_win.width * 1.4f, 1.f);
            l->setPosition({-m_win.width * 0.2f, y});
            lines->addChild(l);
        }
        this->addChild(lines, 15);

        m_flash = CCLayerColor::create({255, 255, 255, 0}, m_win.width * 1.4f, m_win.height * 1.4f);
        m_flash->setPosition({-m_win.width * 0.2f, -m_win.height * 0.2f});
        this->addChild(m_flash, 20);

        m_scareImage = rndi(0, 2);
        buildTimeline();
        this->scheduleUpdate();
        return true;
    }

    void registerWithTouchDispatcher() override {
        CCDirector::sharedDirector()->getTouchDispatcher()->addTargetedDelegate(this, -9999, true);
    }
    bool ccTouchBegan(CCTouch*, CCEvent*) override {
        m_glitch = std::max(m_glitch, 0.7f);
        m_shake = std::max(m_shake, 5.f);
        return true;
    }
    void ccTouchMoved(CCTouch*, CCEvent*) override {}
    void ccTouchEnded(CCTouch*, CCEvent*) override {}
    void ccTouchCancelled(CCTouch*, CCEvent*) override {}

    void update(float dt) override {
        m_time += dt;

        for (auto& e : m_events)
            if (!e.done && m_time >= e.t) { e.done = true; e.fn(); }

        for (auto& t : m_temps) {
            t.ttl -= dt;
            if (t.ttl <= 0.f && t.node) { t.node->removeFromParent(); t.node->release(); t.node = nullptr; }
        }
        m_temps.erase(std::remove_if(m_temps.begin(), m_temps.end(),
            [](Temp const& t) { return !t.node; }), m_temps.end());

        if (m_shake > 0.05f) {
            m_content->setPosition({rnd(-m_shake, m_shake), rnd(-m_shake, m_shake)});
            m_shake = std::max(0.f, m_shake - dt * (m_shake * 3.f + 2.f));
        } else {
            m_content->setPosition({0, 0});
        }

        int bars = m_glitch > 0.8f ? 3 : 1;
        for (int i = 0; i < bars; i++) if (chance(m_glitch)) spawnBar();
        m_glitch = std::max(m_glitchFloor, m_glitch - dt * 1.5f);

        for (auto n : m_noise) {
            if (chance(m_noiseLevel)) {
                n->setVisible(true);
                auto g = static_cast<GLubyte>(rndi(40, 255));
                n->setColor({g, g, g});
                n->setOpacity(static_cast<GLubyte>(rndi(60, 220)));
                n->setContentSize({rnd(2.f, 40.f), rnd(1.f, 3.f)});
                n->setPosition({rnd(0, m_win.width), rnd(0, m_win.height)});
            } else {
                n->setVisible(false);
            }
        }

        if (m_scare) {
            for (auto child : CCArrayExt<CCNode*>(m_scare->getChildren())) {
                auto base = static_cast<float>(child->getTag());
                child->setPositionX(m_win.width / 2.f + base + rnd(-10.f, 10.f));
            }
            if (chance(0.5f)) spawnSlice();
        }

        if (m_text) {
            m_text->setPosition({m_win.width / 2.f + rnd(-1.5f, 1.5f), m_win.height / 2.f + rnd(-1.5f, 1.5f)});
            m_text->setVisible(!chance(0.05f));
        }
    }

private:
    struct Event { float t; std::function<void()> fn; bool done = false; };
    struct Temp  { CCNode* node; float ttl; };

    MenuLayer* m_menu = nullptr;
    CCSize m_win;
    CCNode* m_content = nullptr;
    CCLayerColor* m_bg = nullptr;
    CCLayerColor* m_flash = nullptr;
    CCNode* m_fx = nullptr;
    CCLabelBMFont* m_text = nullptr;
    CCNode* m_scare = nullptr;
    std::vector<CCLayerColor*> m_noise;
    std::vector<Event> m_events;
    std::vector<Temp> m_temps;

    float m_time = 0.f, m_shake = 0.f, m_glitch = 0.f, m_glitchFloor = 0.f, m_noiseLevel = 0.f;
    int m_scareImage = 0;

    void at(float t, std::function<void()> fn) { m_events.push_back({t, std::move(fn)}); }

    void buildTimeline() {
        at(0.00f, [this] { if (auto e = FMODAudioEngine::sharedEngine()) e->pauseAllMusic(true); });
        at(0.40f, [this] { showText(); });
        at(2.30f, [this] { m_noiseLevel = 0.06f; m_glitchFloor = 0.08f; m_shake = 4.f; });
        at(2.80f, [this] { jumpscare(); });
        at(2.80f + CRASH_AFTER_SCREAM, [this] { doCrash(); });
    }

    void showText() {
        m_text = CCLabelBMFont::create(TERROR_TEXT, "chatFont.fnt");
        m_text->setScale(0.5f);
        m_text->setColor({210, 210, 210});
        m_text->setOpacity(0);
        m_text->setPosition({m_win.width / 2.f, m_win.height / 2.f});
        m_content->addChild(m_text, 10);
        m_text->runAction(CCFadeTo::create(1.4f, 230));
    }

    void addTemp(CCNode* node, CCNode* parent, int z, float ttl) {
        node->retain();
        parent->addChild(node, z);
        m_temps.push_back({node, ttl});
    }

    void spawnBar() {
        static const ccColor4B colors[] = {
            {255, 0, 40, 255}, {0, 255, 230, 255}, {255, 255, 255, 255},
            {0, 0, 0, 255}, {120, 0, 0, 255}
        };
        auto c = colors[rndi(0, 4)];
        c.a = static_cast<GLubyte>(rndi(110, 255));
        auto w = rnd(30.f, m_win.width);
        auto bar = CCLayerColor::create(c, w, rnd(2.f, 18.f));
        bar->setPosition({rnd(-40.f, m_win.width - w * 0.5f), rnd(0, m_win.height)});
        addTemp(bar, m_fx, 0, rnd(0.04f, 0.14f));
    }

    float coverScale(CCSprite* s) {
        auto cs = s->getContentSize();
        if (cs.width <= 0 || cs.height <= 0) return 1.f;
        return std::max(m_win.width / cs.width, m_win.height / cs.height);
    }

    void jumpscare() {
        if (m_text) { m_text->removeFromParent(); m_text = nullptr; }
        auto file = scareImage(m_scareImage);
        auto holder = CCNode::create();
        static const ccColor3B rgb[] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}};
        bool ok = false;
        for (int i = 0; i < 3; i++) {
            auto s = CCSprite::create(file);
            if (!s) continue;
            ok = true;
            s->setScale(coverScale(s));
            s->setColor(rgb[i]);
            s->setBlendFunc({GL_ONE, GL_ONE});
            auto off = (i - 1) * rnd(8.f, 16.f);
            s->setTag(static_cast<int>(off));
            s->setPosition({m_win.width / 2.f + off, m_win.height / 2.f});
            holder->addChild(s);
        }
        if (ok) {
            holder->setScale(1.3f);
            holder->runAction(CCEaseExponentialOut::create(CCScaleTo::create(0.18f, 1.f)));
            holder->retain();
            m_content->addChild(holder, 8);
            m_scare = holder;
        }
        m_flash->stopAllActions();
        m_flash->setOpacity(255);
        m_flash->runAction(CCFadeTo::create(0.25f, 0));
        m_shake = 20.f;
        m_glitch = 1.f;
        m_noiseLevel = 0.4f;
        // the one and only sound (real path, not _spr)
        playModSound(1.f);
    }

    void spawnSlice() {
        auto s = CCSprite::create(scareImage(m_scareImage));
        if (!s) return;
        auto scale = coverScale(s);
        auto full = s->getTextureRect();
        auto h = rnd(6.f, full.size.height * 0.08f);
        auto y = rnd(0.f, full.size.height - h);
        s->setTextureRect(CCRect(full.origin.x, full.origin.y + y, full.size.width, h));
        s->setScale(scale);
        auto screenY = m_win.height / 2.f + (full.size.height / 2.f - (y + h / 2.f)) * scale;
        s->setPosition({m_win.width / 2.f + rnd(-70.f, 70.f), screenY});
        if (chance(0.3f)) s->setColor({255, 60, 60});
        addTemp(s, m_content, 8, rnd(0.04f, 0.1f));
    }

    void doCrash() {
        this->unscheduleUpdate();
        std::abort(); // immediate kill: nothing is saved or written
    }
};

} // namespace

class $modify(AutoDecoCrash, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        if (!s_running) {
            s_running = true;
            if (auto o = CrashIntro::create(this)) this->addChild(o, 100000);
        }
        return true;
    }

    void keyBackClicked() { if (s_running) return; MenuLayer::keyBackClicked(); }
    void keyDown(enumKeyCodes key, double t) { if (s_running) return; MenuLayer::keyDown(key, t); }
};
