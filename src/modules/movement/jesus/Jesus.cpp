#include "modules/movement/jesus/Jesus.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::movement {

Jesus::Jesus() : Base("movement.jesus", "Jesus", Category::movement) {
    describe("Walk on water like it's solid ground. Hold sneak to go under.");
    lava_.describe("Walk on lava too.");
}

const Registration<Jesus> registration;

}
