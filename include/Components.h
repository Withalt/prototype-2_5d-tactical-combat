#pragma once

#include <SFML/Graphics.hpp>

struct Transform {
    float x;
    float yDepth;
};

struct Stats {
    int hp;
    int maxHp;
};

struct Weapon {
    int mag = 10;
    float fireCd = 0.0f;
    float rof = 0.16f;
    int reserve = 999;
    bool reloading = false;
    float reloadT = 0.0f;
};

struct Hitbox {
    enum Part { Head, Body, Legs };
    sf::FloatRect localRect;
    Part part;
};
