#include "engine/hook/Manager.hpp"

#include <algorithm>
#include <chrono>
#include <thread>
#include <vector>

namespace bigtittes::engine::hook {

namespace {

std::vector<Installer>& installers() {
    static std::vector<Installer> list;
    return list;
}

std::vector<Remover>& removers() {
    static std::vector<Remover> list;
    return list;
}

std::vector<Ticker>& tickers() {
    static std::vector<Ticker> list;
    return list;
}

}

Registration::Registration(Installer installer, Ticker ticker, Remover remover) {
    installers().push_back(installer);
    removers().push_back(remover);
    if (ticker != nullptr) {
        tickers().push_back(ticker);
    }
}

void install() {
    for (auto installer : installers()) {
        installer();
    }
}

void tick() {
    for (auto ticker : tickers()) {
        ticker();
    }
}

}

namespace bigtittes::engine::hook {

void uninstall() {
    auto& list = removers();
    std::for_each(list.rbegin(), list.rend(), [](Remover remover) {
        if (remover != nullptr) {
            remover();
        }
    });
}

void drain() {
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
}

}
