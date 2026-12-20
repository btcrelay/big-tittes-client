#include "modules/player/fakeLag/FakeLag.hpp"

#include "modules/Manager.hpp"

#include <cmath>

namespace bigtittes::client::feature::impl::player {

FakeLag::FakeLag() : Base("player.fakelag", "FakeLag", Category::player) {
    describe("Simulates lag");
    transmission_offset_.depends_on(mode_, {2});
    mode_.describe(
        "Latency - Delays every packet you send\nRepel - Holds your packets right after you hit a target that's still "
        "hurt\n"
        "Dynamic - Lags while you chase what you're looking at and lines your packets up with its hurt time");
    delay_.describe("How long packets are held");
    transmission_offset_.describe("Spacing between packets let out with no target in sight (ms)");
}

std::string FakeLag::simple_suffix() const {
    return std::string(mode_.value());
}

std::string FakeLag::detailed_suffix() const {
    const std::string text =
        std::string(mode_.value()) + " " + std::to_string(static_cast<int>(std::lround(delay_.value()))) + "ms";
    return repel() && holding_.load() ? "\xC2\xA7"
                                        "c" +
            text
                                      : text;
}

const Registration<FakeLag> registration;

}
