#pragma once

namespace bigtittes::engine::hook {

using Installer = void (*)();
using Ticker = void (*)();
using Remover = void (*)();

struct Registration {
    explicit Registration(Installer installer, Ticker ticker = nullptr, Remover remover = nullptr);
};

void install();
void tick();
void uninstall();
void drain();

}
