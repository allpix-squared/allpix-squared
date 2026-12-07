#include "ReducedPixelChargeWriterModule.hpp"

#include "core/config/Configuration.hpp"
#include "core/geometry/Detector.hpp"
#include "core/messenger/Messenger.hpp"
#include "core/messenger/delegates.h"
#include "core/module/Event.hpp"
#include "core/module/exceptions.h"
#include "objects/Pixel.hpp"
#include "objects/PixelCharge.hpp"
#include "objects/ReducedPixelCharge.hpp"
#include "objects/exceptions.h"

#include <stdexcept>

using namespace allpix;

ReducedPixelChargeWriterModule::ReducedPixelChargeWriterModule(Configuration& config, Messenger* messenger, std::shared_ptr<Detector> detector)
    : Module(config, std::move(detector)), messenger_(messenger) {
    // Require PixelCharge message for single detector
    messenger_->bindSingle<PixelChargeMessage>(this, MsgFlags::REQUIRED);
}

void ReducedPixelChargeWriterModule::initialize() {}

void ReducedPixelChargeWriterModule::run(Event* event) {

	auto pixel_charge_message = messenger_->fetchMessage<PixelChargeMessage>(this, event);

    if(pixel_charge_message == nullptr) {
		LOG(WARNING) << "No PixelCharge message received";
        return;
    }

	LOG(DEBUG) << "Recieved " << pixel_charge_message->getData().size() <<" PixelCharge objects";

	std::vector<ReducedPixelCharge> reduced_charges;
	reduced_charges.reserve(pixel_charge_message->getData().size());

    for(const auto& pixel_charge : pixel_charge_message->getData()) {
        reduced_charges.emplace_back(pixel_charge.getPixel(), static_cast<long>(pixel_charge.getCharge()));
    }

    LOG(DEBUG) << "Dispatching " << reduced_charges.size() << " ReducedPixelCharge objects";

    messenger_->dispatchMessage(this, std::make_shared<ReducedPixelChargeMessage>(std::move(reduced_charges)), event);
}

void ReducedPixelChargeWriterModule::finalize() {}

