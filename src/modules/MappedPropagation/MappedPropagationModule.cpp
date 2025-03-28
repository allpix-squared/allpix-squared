/**
 * @file
 * @brief Implementation of MappedPropagation module
 *
 * @copyright Copyright (c) 2017-2025 CERN and the Allpix Squared authors.
 * This software is distributed under the terms of the MIT License, copied verbatim in the file "LICENSE.md".
 * In applying this license, CERN does not waive the privileges and immunities granted to it by virtue of its status as an
 * Intergovernmental Organization or submit itself to any jurisdiction.
 * SPDX-License-Identifier: MIT
 */

#include "MappedPropagationModule.hpp"

#include <string>
#include <utility>

#include "core/utils/log.h"

using namespace allpix;

MappedPropagationModule::MappedPropagationModule(Configuration& config,
                                                 Messenger* messenger,
                                                 std::shared_ptr<Detector> detector)
    : Module(config, detector), detector_(std::move(detector)), messenger_(messenger) {

    // Enable multithreading
    allow_multithreading();

    // Messages: register for deposited charge messages
    messenger_->bindSingle<DepositedChargeMessage>(this, MsgFlags::REQUIRED);
}

void MappedPropagationModule::initialize() {
    // Check for loaded fields and warn about their futility:
    if(detector_->hasElectricField()) {
        LOG(WARNING) << "The electric field configured for this detector is not used by this module.";
    }

    if(detector_->hasDopingProfile()) {
        LOG(WARNING) << "The doping profile configured for this detector is not used by this module.";
    }
}

void MappedPropagationModule::run(Event* event) {

    // Messages: Fetch the (previously registered) messages for this event from the messenger:
    auto message = messenger_->fetchMessage<DepositedChargeMessage>(this, event);
}
