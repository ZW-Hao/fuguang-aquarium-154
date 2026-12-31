// SPDX-License-Identifier: MIT
// Included by Blue.cpp. A simulation step is 1/60 s.
// A crossing lasts several strokes. The fish keeps its chosen depth through
// individual tail beats and briefly inspects some walls before turning.
void Blue::chooseStroke() {
    auto& sw = swim_;
    const bool turned = sw.clip == Turn;
    if (turned)
        sw.side = -sw.side;
    const bool first = sw.stopRoom == 0;
    const float room = sw.side > 0 ? 480 - x_ * 2 : x_ * 2;
    if (first || turned) {
        // Measure from the gills. The centre of the fan trails this point
        // by ~55 px, while the snout extends another ~42 px towards the wall.
        sw.stopRoom = 70 + 32 * dice();
        if (!first && dice() < .18f)
            sw.stopRoom += 36 + 48 * dice();
        const float depth = 2 * y_;
        // A short crossing need not reach the chosen layer. Continue on
        // the next leg, then sometimes travel along that layer for a while.
        if (first || std::fabs(depth - sw.depth) < 42) {
            const float choice = dice();
            if (!first && choice < .32f)
                sw.depth = bound(depth + 64 * (dice() - .5f), 120, 343);
            else if (!first && choice < .44f)
                sw.depth = 168 + 135 * dice();
            else if (depth < 185 || (depth < 295 && dice() < .5f))
                sw.depth = 330 + 13 * dice();
            else
                sw.depth = 115 + 20 * dice();
        }
    }
    sw.age = 0;
    const float remaining = room - sw.stopRoom;
    const bool arrived = remaining < 18;
    const bool rest = sw.clip != Hover && !turned && !first &&
                      dice() < (arrived ? .54f : .09f);
    if (arrived && !rest) {
        sw.clip = Turn;
        sw.duration = 128 + int(39 * dice());
        sw.retreat = std::fmax(28.f, 188 + dice() * 19 - room);
        sw.goal = bound((sw.depth - 2 * y_) * .22f + (dice() - .5f) * 14, -21, 21);
    } else if (rest) {
        sw.clip = Hover;
        sw.duration = 83 + int(43 * dice());
        sw.speed = arrived ? 1.2f + 2 * dice() : 6 + 6 * dice();
        sw.goal = (dice() - .5f) * .15f;
    } else {
        sw.clip = Glide;
        sw.duration = 81 + int(34 * dice());
        sw.speed = std::fmin(42 + 38 * dice(), remaining * hz / sw.duration);
        sw.goal = (dice() - .5f) * .23f;
    }
}

void Blue::roam() {
    auto& sw = swim_;
    if (++sw.age >= sw.duration)
        chooseStroke();
    const int side = sw.side;
    const float t = float(sw.age) / sw.duration;
    const int n = sw.clip == Glide ? 32 : sw.clip == Hover ? 28 : 48;
    const int start = sw.clip == Glide ? 0 : sw.clip == Hover ? 32 : 60;
    const int j = sw.age * n / sw.duration;
    float vx, vy;
    if (sw.clip == Turn) {
        // The nose crosses first. Ease the gills away from the wall in time
        // for the trailing fin to unfurl, regardless of the turn duration.
        const float u = bound((t - .31f) / .61f, 0, 1);
        const float push = ease(u);
        const float speed = sw.retreat * 6 * u * (1 - u) * hz / (.61f * sw.duration);
        vx = side * (4 * (1 - push) - speed);
        vy = sw.goal * std::sin(pi * t);
        sw.tilt = mix(sw.tilt, sw.goal * .009f, .04f);
        roll_ = mix(roll_, side * sw.tilt * (1 - 2 * push), .071f);
    } else {
        const float cycle = 2 * pi * t;
        const float force = .19f * std::sin(cycle + .24f) + .14f * std::sin(2 * cycle - .56f);
        const float speed = sw.speed * (.94f + (sw.clip == Hover ? .35f : 1.f) * force);
        const float pitch = bound((sw.depth - 2 * y_) * .016f, -.54f, .54f);
        const float aim = sw.clip == Hover ? sw.goal : bound(pitch + sw.goal, -.54f, .59f);
        sw.tilt = mix(sw.tilt, aim, .043f);
        const float angle = sw.tilt + .055f * std::sin(cycle);
        vx = side * speed * std::cos(angle);
        vy = speed * std::sin(angle) + 2 * std::cos(cycle);
        roll_ = mix(roll_, side * angle, .067f);
    }
    const float follow = sw.clip == Turn ? .28f : (sw.clip == Hover ? .082f : .126f);
    sw.vx = mix(sw.vx, vx, follow);
    sw.vy = mix(sw.vy, vy, follow);
    x_ = bound(x_ + .5f * sw.vx / hz, 30, 210);
    // Leave clearance for the fins near the top and bottom.
    if (sw.vy > 0)
        sw.vy = std::fmin(sw.vy, 2.f * (346 - 2 * y_));
    else
        sw.vy = std::fmax(sw.vy, 2.f * (108 - 2 * y_));
    y_ += .5f * sw.vy / hz;
    frame_ = (side > 0 ? 108 : 0) + start + j;
}
