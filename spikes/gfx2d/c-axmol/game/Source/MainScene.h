// Version C: the benchmark scene in Axmol (cocos2d-x style: nodes, sprites, actions, labels).
#pragma once

#include "axmol.h"
#include "common/bench.h"

class MainScene : public ax::Scene {
public:
    bool init() override;
    void update(float delta) override;

private:
    ax::Node *layers[3]{};
    ax::Node *world = nullptr;   // platforms, sprites and signs: scroll with the camera
    ax::Sprite *robots[scene::ROBOTS]{}, *coins[scene::COINS]{};
    ax::Vector<ax::SpriteFrame *> robotFrames, coinFrames;
    ax::Label *signs[scene::SIGN_COUNT]{}, *score = nullptr;
    Bench bench{"axmol"};
};
