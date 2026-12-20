#pragma once

#include "modules/Base.hpp"
#include "engine/sdk/world/PlayerList.hpp"

#include <mutex>
#include <vector>

namespace bigtittes::client::feature::impl::misc {

class TabList final : public Base {
public:
    TabList();

    void render() override;

    void publish(std::vector<engine::sdk::world::PlayerEntry> players);

protected:
    void on_disable() override;

private:
    mutable std::mutex mutex_;
    std::vector<engine::sdk::world::PlayerEntry> players_;
};

}
