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

/**
 * The field data read from files are shared between module instantiations using the static
 * FieldParser's getByFileName method.
 */
FieldParser<double> MappedPropagationModule::field_parser_(FieldQuantity::MAP);
FieldData<double> MappedPropagationModule::read_field() {

    try {
        LOG(TRACE) << "Fetching charge propagation mapping from mesh file";

        // Get field from file
        // FIXME getting warning about empty units for now
        auto field_data = field_parser_.getByFileName(config_.getPath("file_name", true));

        // Check maximum/minimum values of the probability map:
        auto elements = std::minmax_element(field_data.getData()->begin(), field_data.getData()->end());
        if(*elements.first < 0 || *elements.second > 1) {
            throw InvalidValueError(config_,
                                    "file_name",
                                    "Invalid probability values for charge carrier destination mapping, found " +
                                        std::to_string(*elements.first) + " < p < " + std::to_string(*elements.second) +
                                        ", expected 0 < p < 1");
        }

        LOG(INFO) << "Set charge propagation mapping with " << field_data.getDimensions().at(0) << "x"
                  << field_data.getDimensions().at(1) << "x" << field_data.getDimensions().at(2) << " cells";

        // Return the field data
        return field_data;
    } catch(std::invalid_argument& e) {
        throw InvalidValueError(config_, "file_name", e.what());
    } catch(std::runtime_error& e) {
        throw InvalidValueError(config_, "file_name", e.what());
    } catch(std::bad_alloc& e) {
        throw InvalidValueError(config_, "file_name", "file too large");
    }
}
