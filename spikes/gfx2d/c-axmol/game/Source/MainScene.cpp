// Version C: the benchmark scene in Axmol. Axmol's y axis points up, so y values are flipped (H - y).
#include "MainScene.h"

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace ax;
using namespace scene;

static const float H = VIEW_H;

static Color4F Col(unsigned rgb, float a) {
    return Color4F(((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, a);
}

// Paints the shared scenery into a DrawNode (Axmol's vector shapes).
struct NodePainter : Painter {
    DrawNode *d;
    explicit NodePainter(DrawNode *n) : d(n) {}
    void Rect(float x, float y, float w, float h, unsigned rgb, float a) override {
        d->drawSolidRect(Vec2(x, H - y - h), Vec2(x + w, H - y), Col(rgb, a));
    }
    void Circle(float x, float y, float r, unsigned rgb, float a) override {
        d->drawSolidCircle(Vec2(x, H - y), r, 0, 36, Col(rgb, a));
    }
    void Triangle(float x1, float y1, float x2, float y2, float x3, float y3, unsigned rgb, float a) override {
        d->drawTriangle(Vec2(x1, H - y1), Vec2(x2, H - y2), Vec2(x3, H - y3), Col(rgb, a));
    }
    static int Rounded(float x, float y, float w, float h, float r, Vec2 *p) {
        int n = 0;
        const float cx[4] = {x + w - r, x + w - r, x + r, x + r}, cy[4] = {y + r, y + h - r, y + h - r, y + r};
        for (int c = 0; c < 4; c++)
            for (int i = 0; i <= 4; i++) {
                float a = (float)M_PI / 2 * (c + i / 4.f) - (float)M_PI / 2;
                p[n++] = Vec2(cx[c] + r * cosf(a), H - (cy[c] + r * sinf(a)));
            }
        return n;
    }
    void RoundRect(float x, float y, float w, float h, float r, unsigned rgb, float a) override {
        Vec2 p[20];
        int n = Rounded(x, y, w, h, r, p);
        d->drawSolidPoly(p, n, Col(rgb, a), 0, Color4F(0, 0, 0, 0), true);
    }
    void RoundRectLines(float x, float y, float w, float h, float r, float th, unsigned rgb, float a) override {
        Vec2 p[20];
        int n = Rounded(x, y, w, h, r, p);
        d->drawPoly(p, n, true, Col(rgb, a), th / 2);
    }
};

bool MainScene::init() {
    if (!Scene::init()) return false;
    for (int l = 0; l < 3; l++) {
        auto *node = DrawNode::create();
        NodePainter painter(node);
        PaintLayer(l, painter);
        addChild(node, l);
        layers[l] = node;
    }
    world = Node::create();
    addChild(world, 10);

    Platform ps[32];
    for (int i = 0, n = Platforms(ps); i < n; i++)
        for (int c = 0; c < ps[i].len; c++) {
            auto *b = Sprite::create("brick.png");
            b->setAnchorPoint(Vec2(0, 1));
            b->setPosition((ps[i].col + c) * TILE, H - ps[i].row * TILE);
            world->addChild(b, 0);
        }

    for (int f = 0; f < ROBOT_FRAMES; f++)
        robotFrames.pushBack(SpriteFrame::create("robot.png", ax::Rect(f * ROBOT_W, 0, ROBOT_W, ROBOT_W)));
    for (int f = 0; f < COIN_FRAMES; f++)
        coinFrames.pushBack(SpriteFrame::create("coin.png", ax::Rect(f * COIN_W, 0, COIN_W, COIN_W)));
    for (int i = 0; i < ROBOTS; i++) {
        robots[i] = Sprite::createWithSpriteFrame(robotFrames.at(0));
        robots[i]->setAnchorPoint(Vec2(0, 1));
        world->addChild(robots[i], 2);
    }
    for (int i = 0; i < COINS; i++) {
        coins[i] = Sprite::createWithSpriteFrame(coinFrames.at(0));
        coins[i]->setAnchorPoint(Vec2(0, 1));
        world->addChild(coins[i], 1);
    }

    TTFConfig sign("font.ttf", SIGN_SIZE);
    for (int i = 0; i < SIGN_COUNT; i++) {
        signs[i] = Label::createWithTTF(sign, SIGNS[i].text);
        signs[i]->setTextColor(Color4B(Col(SIGNS[i].rgb, 1)));
        signs[i]->enableOutline(Color4B::BLACK, 2);
        signs[i]->setAnchorPoint(Vec2(0, 1));
        signs[i]->setPosition(SIGNS[i].x, H - SIGNS[i].y);
        world->addChild(signs[i], 3);
    }
    TTFConfig hud("font.ttf", HUD_SIZE);
    score = Label::createWithTTF(hud, "SCORE 00000");
    score->enableOutline(Color4B::BLACK, 2);
    score->setAnchorPoint(Vec2(0, 1));
    score->setPosition(24, H - 18);
    addChild(score, 20);
    auto *zone = Label::createWithTTF(hud, "ZONE 3-2");
    zone->setTextColor(Color4B::YELLOW);
    zone->enableOutline(Color4B::BLACK, 2);
    zone->setAnchorPoint(Vec2(0, 1));
    zone->setPosition(840, H - 18);
    addChild(zone, 20);
    for (int i = 0; i < 3; i++) {
        auto *h = Sprite::create("heart.png");
        h->setAnchorPoint(Vec2(0, 1));
        h->setPosition(24 + i * 30, H - 60);
        addChild(h, 20);
    }

    auto *after = EventListenerCustom::create(Director::EVENT_AFTER_DRAW, [this](EventCustom *) { bench.CpuEnd(); });
    _eventDispatcher->addEventListenerWithFixedPriority(after, 1);
    scheduleUpdate();
    return true;
}

void MainScene::update(float) {
    bench.FrameStart();
    static int frame = 0;   // BENCH_SHOT=<file.png>: screenshot after 2 seconds
    if (++frame == 120 && getenv("BENCH_SHOT")) {
        std::string path = getenv("BENCH_SHOT");
        utils::captureScreen([path](RefPtr<Image> img) { img->saveToFile(path, false); printf("SHOT %s\n", path.c_str()); fflush(stdout); });
    }
    double t = bench.T();
    float cam = CameraX(t);
    for (int l = 0; l < 3; l++) layers[l]->setPositionX(-cam * FACTOR[l]);
    world->setPositionX(-cam);
    for (int i = 0; i < ROBOTS; i++) {
        float x, y;
        bool flip;
        int f;
        Robot(i, t, &x, &y, &flip, &f);
        robots[i]->setSpriteFrame(robotFrames.at(f));
        robots[i]->setFlippedX(flip);
        robots[i]->setPosition(x, H - y);
    }
    for (int i = 0; i < COINS; i++) {
        float x, y;
        int f;
        Coin(i, t, &x, &y, &f);
        coins[i]->setSpriteFrame(coinFrames.at(f));
        coins[i]->setPosition(x, H - y);
    }
    for (int i = 0; i < SIGN_COUNT; i++) signs[i]->setOpacity((uint8_t)(255 * SignAlpha(i, t)));
    char s[32];
    snprintf(s, sizeof s, "SCORE %05d", (int)t * 37 % 100000);
    if (score->getString() != s) score->setString(s);
}
