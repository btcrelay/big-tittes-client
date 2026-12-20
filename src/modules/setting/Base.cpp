#include "modules/setting/Base.hpp"

#include "modules/Base.hpp"

namespace bigtittes::client::feature::setting {

Base::Base(feature::Base& owner, std::string id, std::string name, Kind kind)
    : id_(std::move(id)), name_(std::move(name)), kind_(kind), owner_(&owner) {
}

void Base::register_setting() {
    owner_->add_setting(*this);
}

}
